// Bluetooth LE and Wi-Fi reception through Windows.
using System.Collections.Concurrent;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Text;
using Windows.Devices.Bluetooth;
using Windows.Devices.Bluetooth.Advertisement;
using Windows.Devices.Radios;

namespace PatrolSense;

public readonly record struct Sighting(ulong Mac, Match Match, int Rssi, string Source);

public sealed class Radio : IDisposable
{
    public readonly ConcurrentQueue<Sighting> Found = new();
    public long Heard;
    public volatile bool BluetoothOn, WifiOn;
    public volatile string BluetoothNote = "Starting", WifiNote = "Starting";

    readonly BluetoothLEAdvertisementWatcher watcher = new() { ScanningMode = BluetoothLEScanningMode.Passive };
    readonly CancellationTokenSource stop = new();
    volatile bool useWifi;
    public bool UseWifi { get => useWifi; set => useWifi = value; }

    public void Start()
    {
        try { watcher.AllowExtendedAdvertisements = true; } catch (Exception) { /* older adapters can't */ }
        watcher.Received += OnAdvertisement;
        watcher.Stopped += (_, e) => { BluetoothOn = false; BluetoothNote = e.Error == BluetoothError.RadioNotAvailable ? "Bluetooth is off" : $"Stopped: {e.Error}"; };
        Task.Run(KeepBluetoothRunning);
        new Thread(WifiLoop) { IsBackground = true, Name = "Wi-Fi scan" }.Start();
    }

    async Task KeepBluetoothRunning()
    {
        while (!stop.IsCancellationRequested)
        {
            try
            {
                BluetoothAdapter? adapter = await BluetoothAdapter.GetDefaultAsync();
                Windows.Devices.Radios.Radio? radio = adapter == null ? null : await adapter.GetRadioAsync();
                if (adapter == null) { BluetoothOn = false; BluetoothNote = "No Bluetooth adapter"; }
                else if (!adapter.IsLowEnergySupported) { BluetoothOn = false; BluetoothNote = "No Bluetooth LE support"; }
                else if (radio != null && radio.State != RadioState.On) { BluetoothOn = false; BluetoothNote = "Bluetooth is off"; }
                else
                {
                    if (watcher.Status is not (BluetoothLEAdvertisementWatcherStatus.Started or BluetoothLEAdvertisementWatcherStatus.Stopping)) watcher.Start();
                    await Task.Delay(300);
                    BluetoothOn = watcher.Status == BluetoothLEAdvertisementWatcherStatus.Started;
                    BluetoothNote = BluetoothOn ? "Listening" : $"Bluetooth {watcher.Status}";
                }
            }
            catch (Exception e) { BluetoothOn = false; BluetoothNote = e.Message.Trim(); }
            try { await Task.Delay(3000, stop.Token); } catch (OperationCanceledException) { }
        }
    }

    void OnAdvertisement(BluetoothLEAdvertisementWatcher w, BluetoothLEAdvertisementReceivedEventArgs e)
    {
        Interlocked.Increment(ref Heard);
        if (e.RawSignalStrengthInDBm <= -127) return;       // Windows' "went out of range" marker
        Match m = Signatures.Ble(e.BluetoothAddress, e.Advertisement.DataSections.Select(s => (s.DataType, s.Data.ToArray())));
        if (m.Found) Found.Enqueue(new(e.BluetoothAddress, m, e.RawSignalStrengthInDBm, "Bluetooth"));
    }

    // Windows can only list Wi-Fi access points. Asking for a fresh scan makes the
    // adapter send ordinary probe requests, the same as opening the Wi-Fi menu.
    void WifiLoop()
    {
        nint client = 0;
        var seen = new Dictionary<ulong, ulong>();
        while (!stop.IsCancellationRequested)
        {
            if (!useWifi) { WifiOn = false; WifiNote = "Turned off"; }
            else
            {
                try
                {
                    if (client == 0 && WlanOpenHandle(2, 0, out _, out client) is var err and not 0) { client = 0; WifiOn = false; WifiNote = $"Wi-Fi service error {err}"; }
                    if (client != 0) ScanOnce(client, seen);
                }
                catch (Exception e) { WifiOn = false; WifiNote = e.Message.Trim(); }
            }
            stop.Token.WaitHandle.WaitOne(useWifi ? 4000 : 1000);
        }
        if (client != 0) WlanCloseHandle(client, 0);
    }

    void ScanOnce(nint client, Dictionary<ulong, ulong> seen)
    {
        uint r = WlanEnumInterfaces(client, 0, out nint list);
        if (r != 0) { WifiOn = false; WifiNote = $"Wi-Fi error {r}"; return; }
        var ids = new List<Guid>();
        int count = Marshal.ReadInt32(list);
        for (int i = 0; i < count; i++) ids.Add(Marshal.PtrToStructure<Guid>(list + 8 + i * 532));
        WlanFreeMemory(list);
        if (ids.Count == 0) { WifiOn = false; WifiNote = "No Wi-Fi adapter"; return; }

        string note = "Wi-Fi is off";
        bool ok = false;
        foreach (Guid id in ids)
        {
            Guid g = id;
            uint scan = WlanScan(client, ref g, 0, 0, 0);
            r = WlanGetNetworkBssList(client, ref g, 0, 3, false, 0, out nint bss);
            if (r == 5 || scan == 5) { note = "Allow Location in Windows"; if (r == 0) WlanFreeMemory(bss); continue; }
            if (r != 0) continue;
            ok = true;
            int n = Marshal.ReadInt32(bss, 4);
            for (int i = 0; i < n; i++) ReadEntry(bss + 8 + i * 360, seen);
            WlanFreeMemory(bss);
        }
        if (seen.Count > 5000) seen.Clear();
        WifiOn = ok;
        WifiNote = ok ? "Scanning" : note;
    }

    void ReadEntry(nint e, Dictionary<ulong, ulong> seen)
    {
        int ssidLen = Math.Min(Marshal.ReadInt32(e), 32);
        var raw = new byte[ssidLen];
        Marshal.Copy(e + 4, raw, 0, ssidLen);
        ulong mac = 0;
        for (int i = 0; i < 6; i++) mac = mac << 8 | Marshal.ReadByte(e, 40 + i);
        int rssi = Marshal.ReadInt32(e, 56);
        ulong stamp = (ulong)Marshal.ReadInt64(e, 80);      // when Windows last heard this one
        if (seen.TryGetValue(mac, out ulong old) && old == stamp) return;   // cached, not a new beacon
        bool first = !seen.ContainsKey(mac);
        seen[mac] = stamp;
        long age = DateTime.UtcNow.ToFileTimeUtc() - (long)stamp;
        if (first && age > TimeSpan.FromSeconds(10).Ticks) return;
        Interlocked.Increment(ref Heard);
        Match m = Signatures.Wifi(mac, Encoding.UTF8.GetString(raw));
        if (m.Found) Found.Enqueue(new(mac, m, rssi, "Wi-Fi"));
    }

    public void Dispose()
    {
        stop.Cancel();
        try { watcher.Stop(); } catch (Exception) { }
    }

    [DllImport("wlanapi.dll")] static extern uint WlanOpenHandle(uint version, nint reserved, out uint negotiated, out nint handle);
    [DllImport("wlanapi.dll")] static extern uint WlanCloseHandle(nint handle, nint reserved);
    [DllImport("wlanapi.dll")] static extern uint WlanEnumInterfaces(nint handle, nint reserved, out nint list);
    [DllImport("wlanapi.dll")] static extern uint WlanScan(nint handle, ref Guid id, nint ssid, nint ie, nint reserved);
    [DllImport("wlanapi.dll")] static extern uint WlanGetNetworkBssList(nint handle, ref Guid id, nint ssid, int type, bool secure, nint reserved, out nint list);
    [DllImport("wlanapi.dll")] static extern void WlanFreeMemory(nint p);
}
