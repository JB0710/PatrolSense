// What the app knows and decides, with no Android calls, so it can be run and drawn on a PC.
using System.Collections.Concurrent;

namespace PatrolSense;

public readonly record struct Sighting(ulong Mac, Match Match, int Rssi, string Source);
public enum Tone { Beep, Close, Chime }

public sealed class Settings
{
    public Region Region = Region.Kansas;
    public int Sensitivity = 1, CloseRange = 1, Sound = 2, Border = 1;
    public bool RouterAlerts, FlockAlerts = true, UseWifi = true, UseMic = true, Night, Log, Pair, Background;
    public HashSet<ulong> Ignored = [];
}

/// <summary>Everything the app needs from the phone.</summary>
public interface IHost
{
    bool BluetoothOn { get; }
    bool WifiOn { get; }
    bool MicOn { get; }
    string BluetoothNote { get; }
    string WifiNote { get; }
    string MicNote { get; }
    string Version { get; }
    (int Percent, bool Charging) Battery { get; }
    void Play(Tone tone, int volume);
    void Save();
    void Exit();
    /// <summary>Opens the phone setting that is stopping a feature. False if nothing is.</summary>
    bool Fix(string feature);
    void Log(string line);
    void ShareLog();
    string RtlSdrNote { get; }
    void CheckRtlSdr();
}

public sealed class Core
{
    public readonly Settings Cfg;
    public readonly Detector Detector;
    public readonly SirenDetector Ear = new();
    public readonly ConcurrentQueue<Sighting> Found = new();
    public readonly IHost Host;
    public long HeardTotal;
    public long BoardSeenMs = long.MinValue / 2;   // when the board's pairing beacon was last heard
    public bool Paired;                             // paired with the board: it does the alerting, we stay quiet
    public byte StatusByte;                         // broadcast to the board: bits 0-1 level, 2 camera, 3 drone, 4 siren

    public Status Status = new();
    public SirenKind Siren;
    public float SirenLevel;
    public Trend SirenTrend;
    public bool Muted, Demo, FlashOn;
    public int Heard;

    readonly SirenDetector demoEar = new();
    readonly SirenVoice demoWail = new(0.3), demoYelp = new(3.2);
    readonly Random noise = new();
    readonly float[] demoSound = new float[SirenDetector.Rate * 3 / 10];
    long demoStart, demoAt, beepAt, flashAt, heardAt, heardBefore, dismissedUntil, logAt;
    int logged;
    bool hadCamera;

    public Core(Settings cfg, IHost host) { Cfg = cfg; Host = host; Detector = new Detector(cfg); }

    public bool Alerting => Status.Shown != null || Siren != SirenKind.None;
    public int Level => Math.Max(Status.Shown is Track t ? Detector.Level(t.Rssi) : 0, Siren != SirenKind.None ? 50 + (int)SirenLevel / 2 : 0);

    public void Tick(long now)
    {
        while (Found.TryDequeue(out Sighting s)) if (!Demo) Detector.Observe(s.Mac, s.Match, s.Rssi, s.Source, now);
        if (Demo) RunDemo(now);
        Status = Detector.Evaluate(now);
        SirenDetector ear = Demo ? demoEar : Ear;
        Siren = Cfg.UseMic && now >= dismissedUntil ? ear.Kind : SirenKind.None;
        SirenLevel = ear.Level;
        SirenTrend = ear.Trend;
        if (!Alerting) Muted = false;                               // mute lasts for one encounter

        // Paired with the board: it becomes the only thing that alerts. We keep detecting and
        // broadcast our status so it can alert on what only the phone hears (sirens, later SDR).
        Paired = Cfg.Pair && now - BoardSeenMs < 6000;
        StatusByte = (byte)((int)Status.State | (Status.Camera != null ? 4 : 0)
            | (Status.Shown?.Match.Vendor == Vendor.Drone ? 8 : 0) | (Siren != SirenKind.None ? 16 : 0));

        bool siren = Siren != SirenKind.None;
        int gap = siren ? 350 : Detector.BeepInterval(Status.State, Level);
        if (gap > 0 && !Muted && !Paired && now - beepAt >= gap)
        {
            beepAt = now;
            Host.Play(siren || Status.State == State.Close ? Tone.Close : Tone.Beep, Cfg.Sound);
        }
        if (Status.Camera != null && !hadCamera && Status.State == State.Clear && !siren && !Muted && !Paired) Host.Play(Tone.Chime, Cfg.Sound);
        hadCamera = Status.Camera != null;
        if (Paired) FlashOn = false;                               // the board carries the visual alert
        else if (now - flashAt >= Detector.FlashInterval(Level)) { flashAt = now; FlashOn = !FlashOn; }

        if (Cfg.Log && !Demo) WriteLog(now);
        if (now - heardAt >= 1000)
        {
            long total = Interlocked.Read(ref HeardTotal);
            Heard = heardAt == 0 ? 0 : (int)((total - heardBefore) * 1000 / (now - heardAt));
            heardBefore = total;
            heardAt = now;
        }
    }

    // The banner names the device that's in range (color still shows proximity: red close, amber detected).
    // Clear + listening returns "" so the UI hides the banner entirely.
    public string Title => Siren != SirenKind.None ? "SIREN HEARD" : Status.Signal ? "EMERGENCY VEHICLE"
        : Status.Best is Track b ? Signatures.Name(b.Match.Vendor).ToUpperInvariant()
        : Status.Camera != null ? "FLOCK CAMERA"
        : Demo || Host.BluetoothOn ? "" : Host.WifiOn ? "BLUETOOTH OFF" : "NOT LISTENING";

    void WriteLog(long now)
    {
        int code = Siren != SirenKind.None ? 4 : Status.State != State.Clear ? (int)Status.State + (Status.Signal ? 8 : 0) : Status.Camera != null ? 3 : 0;
        if (code == logged && (code == 0 || now - logAt < 5000)) return;
        logged = code;
        logAt = now;
        string state = new[] { "clear", "detected", "close", "camera", "siren" }[code & 7];
        Host.Log($"{DateTime.Now:yyyy-MM-ddTHH:mm:ss},{state}," + (code == 4 ? $"{Siren},,Microphone,," : Status.Shown is Track t
            ? $"{t.Name(now)},{t.MacText},{t.Source},{(int)t.Rssi},{Detector.Confidence(t.Match)}" : ",,,,"));
    }

    public void ToggleDemo(long now)
    {
        Demo = !Demo;
        demoStart = now;
        dismissedUntil = 0;
        Detector.Reset();
        demoEar.Reset();
    }

    public void ToggleMute() => Muted = !Muted && Alerting;

    public void Ignore(long now)
    {
        if (Siren != SirenKind.None) dismissedUntil = now + 60000;
        else if (Status.Shown is Track t) Ignore(t.Mac);
    }

    public void Ignore(ulong mac)
    {
        if (Demo) return;
        Cfg.Ignored.Add(mac);
        Host.Save();
    }

    // Plays a police car whose light bar comes on, a Flock camera, then a siren, through the real detection path.
    void RunDemo(long now)
    {
        if (now - demoAt < 300) return;
        demoAt = now;
        long t = (now - demoStart) % 78000;
        for (int i = 0; i < demoSound.Length; i++) demoSound[i] = (noise.NextSingle() - 0.5f) * 0.01f;
        if (t is > 54000 and < 63000) demoWail.Add(demoSound, 0.05f);
        if (t is >= 63000 and < 68000) demoYelp.Add(demoSound, 0.15f);
        demoEar.Feed(demoSound);
        if (t is > 41000 and < 51000) Detector.Observe(0xB41E52DE4002, Signatures.Mac(0xB41E52DE4002), (int)(-58 - 30 * Math.Abs(t - 46000) / 5000.0), "Demo", now);
        if (t is >= 3000 and <= 27000) Detector.Observe(0x0025DFDE4001, Signatures.Mac(0x0025DFDE4001) with { Signal = t is > 9000 and < 21000 }, (int)(-48 - 44 * Math.Abs(t - 15000) / 12000.0), "Demo", now);
    }
}
