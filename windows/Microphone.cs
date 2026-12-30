// Live microphone sound for the siren detector. Nothing is recorded, saved or sent.
using System.Runtime.InteropServices;

namespace PatrolSense;

public sealed class Microphone : IDisposable
{
    public readonly SirenDetector Siren = new() { OwnTone = Sound.IsPlaying };
    public volatile bool On;
    public volatile string Note = "Starting";
    public bool Blocked => Note.StartsWith("Allow", StringComparison.Ordinal);
    volatile bool enabled, stop;
    public bool Enabled { get => enabled; set => enabled = value; }

    public void Start() => new Thread(Loop) { IsBackground = true, Name = "Microphone" }.Start();
    public void Dispose() => stop = true;

    void Loop()
    {
        while (!stop)
        {
            if (enabled)
            {
                try { Capture(); }
                catch (Exception e)
                {
                    Note = (uint)e.HResult switch
                    {
                        0x80070005 => "Allow microphone access",
                        0x80070490 => "No microphone",
                        0x88890004 => "Microphone disconnected",
                        0x8889000A => "Microphone in use",
                        _ => $"Microphone error {e.HResult:X8}",
                    };
                }
                Siren.Reset();
            }
            else Note = "Off";
            On = false;
            for (int i = 0; i < 20 && !stop && (enabled || i < 2); i++) Thread.Sleep(100);
        }
    }

    void Capture()
    {
        var finder = (IMMDeviceEnumerator)new MMDeviceEnumerator();
        finder.GetDefaultAudioEndpoint(1, 0, out IMMDevice device);
        // Raw mode skips Windows' voice clean-up, which would treat a siren as noise and remove it.
        IAudioClient2 client = Open(device, true) ?? Open(device, false)!;
        Guid id = typeof(IAudioCaptureClient).GUID;
        client.GetService(ref id, out object service);
        var capture = (IAudioCaptureClient)service;
        client.Start();
        var sound = new float[SirenDetector.Rate];
        long lastSound = Environment.TickCount64;
        try
        {
            while (!stop && enabled)
            {
                Thread.Sleep(30);
                capture.GetNextPacketSize(out uint waiting);
                while (waiting > 0)
                {
                    capture.GetBuffer(out nint data, out uint frames, out uint flags, out _, out _);
                    int n = (int)Math.Min(frames, sound.Length);
                    if ((flags & 2) != 0) Array.Clear(sound, 0, n); else Marshal.Copy(data, sound, 0, n);
                    capture.ReleaseBuffer(frames);
                    if (sound.AsSpan(0, n).IndexOfAnyExcept(0f) >= 0) lastSound = Environment.TickCount64;
                    Siren.Feed(sound.AsSpan(0, n));
                    capture.GetNextPacketSize(out waiting);
                }
                // A working microphone always has some hiss. Pure silence means it is muted or blocked.
                On = Environment.TickCount64 - lastSound < 3000;
                Note = On ? "Listening" : "Microphone is silent or muted";
            }
        }
        finally { client.Stop(); Marshal.FinalReleaseComObject(capture); Marshal.FinalReleaseComObject(client); }
    }

    static IAudioClient2? Open(IMMDevice device, bool raw)
    {
        Guid id = typeof(IAudioClient2).GUID;
        device.Activate(ref id, 23, 0, out object o);
        var client = (IAudioClient2)o;
        try
        {
            if (raw)
            {
                var p = new ClientProperties { Size = 16, Options = 1 };
                client.SetClientProperties(ref p);
            }
            var f = new WaveFormat { Tag = 3, Channels = 1, Rate = SirenDetector.Rate, BytesPerSecond = SirenDetector.Rate * 4, Block = 4, Bits = 32 };
            client.Initialize(0, 0x88000000, 5_000_000, 0, ref f, 0);            // shared, let Windows convert the format, 0.5 s buffer
            return client;
        }
        catch (Exception) when (raw) { Marshal.FinalReleaseComObject(client); return null; }
    }

    [StructLayout(LayoutKind.Sequential)] struct ClientProperties { public uint Size; public int Offload, Category, Options; }
    [StructLayout(LayoutKind.Sequential, Pack = 2)] struct WaveFormat { public ushort Tag, Channels; public uint Rate, BytesPerSecond; public ushort Block, Bits, Extra; }

    [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class MMDeviceEnumerator;

    [ComImport, Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IMMDeviceEnumerator
    {
        void EnumAudioEndpoints(int flow, uint mask, out nint devices);
        void GetDefaultAudioEndpoint(int flow, int role, out IMMDevice device);
    }

    [ComImport, Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IMMDevice { void Activate(ref Guid id, uint context, nint parameters, [MarshalAs(UnmanagedType.IUnknown)] out object o); }

    [ComImport, Guid("726778CD-F60A-4EDA-82DE-E47610CD78AA"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IAudioClient2
    {
        void Initialize(int mode, uint flags, long buffer, long period, ref WaveFormat format, nint session);
        void GetBufferSize(out uint frames);
        void GetStreamLatency(out long latency);
        void GetCurrentPadding(out uint frames);
        void IsFormatSupported(int mode, nint format, out nint closest);
        void GetMixFormat(out nint format);
        void GetDevicePeriod(out long normal, out long minimum);
        void Start();
        void Stop();
        void Reset();
        void SetEventHandle(nint handle);
        void GetService(ref Guid id, [MarshalAs(UnmanagedType.IUnknown)] out object service);
        void IsOffloadCapable(int category, out int capable);
        void SetClientProperties(ref ClientProperties p);
    }

    [ComImport, Guid("C8ADBD64-E71E-48A0-A4DE-185C395CD317"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IAudioCaptureClient
    {
        void GetBuffer(out nint data, out uint frames, out uint flags, out ulong position, out ulong time);
        void ReleaseBuffer(uint frames);
        void GetNextPacketSize(out uint frames);
    }
}
