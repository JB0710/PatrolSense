// Detection logic, matching PatrolSense/detector.cpp in the ESP32 firmware.
using System.Text;

namespace PatrolSense;

public enum State { Clear, Detected, Close }
public enum Region { Kansas, AllUS }
public enum Trend { Unknown, Steady, Closing, Leaving }
public enum Vendor { None, Axon, WatchGuard, DigitalAlly, Motorola, Utility, Vievu, Icop, MobileVision, IntlPolice, ProVision, Zepcam, Router, Flock, FlockAudio, Drone, Glasses, Gunshot, Alpr, Radio }

public readonly record struct Match(Vendor Vendor, int Conf, bool Signal = false)
{
    public bool Found => Vendor != Vendor.None;
    public Match Or(Vendor v, int conf) => conf > Conf ? new Match(v, conf) : this;
}

public sealed class Track
{
    public ulong Mac;
    public Match Match;
    public string Source = "";
    public float Rssi, Slow;
    public int Hits;
    public long LastSeen, SignalFirst, SignalLast = long.MinValue / 2;
    /// <summary>
    /// Axon Signal tells nearby cameras to record when a light bar comes on, or for other triggers, and
    /// lasts 30 seconds. Anything sending the same message for longer isn't a trigger, so it goes back to plain Axon.
    /// </summary>
    public bool SignalActive(long now) => now - SignalLast <= 8000 && SignalLast - SignalFirst <= 40000;
    public string Name(long now) => SignalActive(now) ? "Emergency Vehicle Alert" : Signatures.Name(Match.Vendor);
    public bool IsCamera => Signatures.IsCamera(Match.Vendor);
    public string MacText => string.Join(":", Enumerable.Range(0, 6).Select(i => ((byte)(Mac >> (40 - 8 * i))).ToString("X2")));
    public Trend Trend => Hits < 5 ? Trend.Unknown : Rssi - Slow > 2.5f ? Trend.Closing : Rssi - Slow < -2.5f ? Trend.Leaving : Trend.Steady;
    /// <summary>Fixed per device to spread the dots out. This is NOT a bearing.</summary>
    public int Angle
    {
        get
        {
            uint h = 2166136261;
            for (int i = 5; i >= 0; i--) h = (h ^ (byte)(Mac >> (8 * i))) * 16777619;
            return (int)((h ^ h >> 15) % 360);
        }
    }
}

public sealed class Status
{
    public State State;
    public Track? Best, Camera;
    public Vendor Possible;
    public bool Signal;
    public Track? Shown => Best ?? Camera;
}

public static class Signatures
{
    // Prefixes from the IEEE registry, except D8:1F:65, which other open-source
    // detectors attribute to Axon from field captures.
    static readonly Dictionary<uint, Match> Oui = new()
    {
        [0x0025DF] = new(Vendor.Axon, 75), [0xD81F65] = new(Vendor.Axon, 65), [0x001D96] = new(Vendor.WatchGuard, 70),
        [0x0023BD] = new(Vendor.DigitalAlly, 70), [0xFC019E] = new(Vendor.Vievu, 75), [0x001BBE] = new(Vendor.Icop, 70),
        [0x001C3F] = new(Vendor.IntlPolice, 75), [0x0009BC] = new(Vendor.Utility, 45), [0x0016ED] = new(Vendor.Utility, 45),
        [0x9C83BF] = new(Vendor.ProVision, 55), [0x48468D] = new(Vendor.Zepcam, 75),
        // Motorola Solutions police land-mobile radios (APX etc.); alert strongly (conf 75, fires at any sensitivity
        // like Axon/Flock/drone). These OUIs also cover some Motorola consumer gear, so expect the odd false positive.
        [0x4CCC34] = new(Vendor.Motorola, 75), [0x00047D] = new(Vendor.Motorola, 75), [0x001F92] = new(Vendor.Motorola, 75),
        [0x001885] = new(Vendor.Motorola, 75), [0x10746F] = new(Vendor.Motorola, 75), [0xB8E28C] = new(Vendor.Motorola, 75),
        [0x003044] = new(Vendor.Router, 35), [0x00E01C] = new(Vendor.Router, 35), [0xB41E52] = new(Vendor.Flock, 75),
        // Flock Safety Wi-Fi OUIs (community-confirmed via DeFlock/Flock-You field data). The camera's
        // Wi-Fi wakes only briefly to upload, so a hit may take time; these may need field validation.
        [0x70C94E] = new(Vendor.Flock, 65), [0x3C9180] = new(Vendor.Flock, 65), [0xD8F3BC] = new(Vendor.Flock, 65),
        [0x145AFC] = new(Vendor.Flock, 75),   // Flock Safety OUI (Argus DB, confidence >=70). e4:aa:ea:80 is handled in Mac().
        // Non-Flock ALPR / plate-reader vendors (Argus DB high-confidence set).
        [0x0CBF15] = new(Vendor.Alpr, 70),    // Genetec AutoVu
        [0x00173D] = new(Vendor.Alpr, 70),    // Neology
        [0x0024AE] = new(Vendor.Alpr, 70),    // IDEMIA
        [0x947BBE] = new(Vendor.Alpr, 65),    // Ubicquia (pole-mounted)
        // Gunshot acoustic sensors (ShotSpotter / SoundThinking) - Argus DB + RFSentinel.
        [0xD411D6] = new(Vendor.Gunshot, 75),
        // Additional police-radio OUIs. Motorola Solutions block (Argus DB), plus Kenwood LMR.
        [0x002437] = new(Vendor.Motorola, 75),
        [0xE0DADC] = new(Vendor.Radio, 45),   // Kenwood land-mobile radio
        // Drone / UAS maker OUIs (Argus DB) - catches a drone over Wi-Fi/BLE even without a Remote ID broadcast.
        [0x882985] = new(Vendor.Drone, 60),   // DJI
        [0x00267E] = new(Vendor.Drone, 60),   // Parrot
        [0x381D14] = new(Vendor.Drone, 60),   // Skydio
    };
    static readonly byte[] BaseUuid = [0xFB, 0x34, 0x9B, 0x5F, 0x80, 0, 0, 0x80, 0, 0x10, 0, 0];
    // Full 128-bit service UUIDs, stored little-endian as they arrive on-air (reverse of the printed form).
    // Flock Safety battery service (Argus DB + RFSentinel); matching these is a strong Flock hit (conf 80).
    static readonly byte[][] FlockUuid128 =
    [
        [0x6F, 0x2E, 0x17, 0xDF, 0x14, 0x18, 0xE5, 0x9F, 0xA8, 0x46, 0x32, 0x95, 0x38, 0xBB, 0xCC, 0xE8], // e8ccbb38-9532-46a8-9fe5-1814df172e6f
        [0xF6, 0x6F, 0xA2, 0xE9, 0x7E, 0x96, 0x38, 0xA6, 0xD7, 0x42, 0xD2, 0xAD, 0xC1, 0x44, 0xC9, 0x20], // 20c944c1-add2-42d7-a638-967ee9a26ff6
    ];
    // Motorola Solutions push-to-talk service UUID (Argus DB + RFSentinel).
    static readonly byte[] MotoPttUuid128 =
        [0x8F, 0x95, 0xC0, 0x2A, 0x87, 0x0A, 0xF7, 0x95, 0x52, 0x46, 0x94, 0x83, 0x58, 0xAE, 0x20, 0x23]; // 2320ae58-8394-4652-95f7-0a872ac0958f

    public static bool IsCamera(Vendor v) => v is Vendor.Flock or Vendor.FlockAudio;

    public static string Name(Vendor v) => v switch
    {
        Vendor.Axon => "LEO Proximity", Vendor.WatchGuard => "WatchGuard", Vendor.DigitalAlly => "Digital Ally",
        Vendor.Motorola => "Motorola Radio", Vendor.Utility => "Utility BodyWorn", Vendor.Vievu => "Vievu",
        Vendor.Icop => "ICOP dash cam", Vendor.MobileVision => "Mobile-Vision", Vendor.IntlPolice => "Intl Police Tech",
        Vendor.ProVision => "Pro-Vision", Vendor.Zepcam => "Zepcam", Vendor.Router => "Vehicle router",
        Vendor.Flock => "Flock Camera Detected", Vendor.FlockAudio => "Flock audio sensor", Vendor.Drone => "Drone Detected",
        Vendor.Glasses => "Recording Glasses", Vendor.Gunshot => "Gunshot Sensor", Vendor.Alpr => "ALPR Camera Detected",
        Vendor.Radio => "Police Radio", _ => "",
    };

    public static Match Mac(ulong mac)
    {
        Match m = Oui.GetValueOrDefault((uint)(mac >> 24));
        if (mac >> 24 == 0x0050C2 && ((mac >> 12) & 0xFFF) is 0x6DC or 0xA4B) m = m.Or(Vendor.MobileVision, 70);
        if (mac >> 16 == 0xE4AAEA80) m = m.Or(Vendor.Flock, 70);   // Flock Safety ALPR MAC block (Argus DB)
        return m;
    }

    static bool Has(byte[] d, string s) => d.AsSpan().IndexOf(Encoding.ASCII.GetBytes(s)) >= 0;
    // Flock Raven audio/gunshot service: short-form IDs 0x3000 (gunshot_detect) through 0x3500, on a 0x100 boundary.
    static bool Raven(int u) => u is >= 0x3000 and <= 0x3500 && (u & 0xFF) == 0;

    static int FlockName(string s)
    {
        if (s.StartsWith("FS Ext Battery", StringComparison.Ordinal)) return 80;
        if (s.Length >= 12 && s.StartsWith("Penguin-", StringComparison.Ordinal) && s[8..].All(char.IsAsciiDigit)) return 70;
        if (s.Length >= 7 && s.StartsWith("FS-", StringComparison.Ordinal) && s[3..].All(char.IsAsciiHexDigit)) return 70;
        return s.StartsWith("flock", StringComparison.OrdinalIgnoreCase) ? 55 : 0;
    }

    public static Match Ble(ulong mac, IEnumerable<(byte Type, byte[] Data)> sections)
    {
        Match m = Mac(mac);
        bool company = false, service = false, flockCid = false, raven = false, signal = false, camera = false, drone = false,
             glasses = false, moto = false, flockBatt = false;
        int name = 0;
        foreach (var (type, d) in sections)
        {
            if (Has(d, "BWCDEVICE") || Has(d, "ECIVEDCWB")) { camera = true; m = m.Or(Vendor.Axon, 90); }
            // Published descriptions of the trigger: service data FE6C with a 24-byte message.
            signal |= type == 0x16 && d.Length == 26 && d[0] == 0x6C && d[1] == 0xFE;
            // Drone Remote ID (ASTM F3411): service data UUID 0xFFFA then ODID app code 0x0D (BT4 and BT5).
            drone |= type == 0x16 && d.Length >= 3 && d[0] == 0xFA && d[1] == 0xFF && d[2] == 0x0D;
            if (Has(d, "BodyWorn Remote")) m = m.Or(Vendor.Utility, 80);
            if (type == 0xFF && d.Length >= 2)
            {
                int cid = d[0] | d[1] << 8;
                company |= cid == 0x034D;
                flockCid |= cid == 0x09C8;
                glasses |= cid is 0x0D53 or 0x03C2 or 0x060C;   // Ray-Ban/Luxottica, Snap, Vuzix camera glasses (RFSentinel)
                moto |= cid == 0x04EC;                          // Motorola Solutions (RFSentinel)
            }
            if (type is 0x08 or 0x09) name = Math.Max(name, FlockName(Encoding.UTF8.GetString(d).TrimEnd('\0')));
            if (type is 0x02 or 0x03 or 0x16)
                for (int k = 0; k + 1 < (type == 0x16 ? Math.Min(2, d.Length) : d.Length); k += 2)
                {
                    int u = d[k] | d[k + 1] << 8;
                    service |= u is 0xFC81 or 0xFE6B or 0xFE6C;
                    glasses |= u == 0xFE45;                      // smart-glasses service UUID (RFSentinel)
                    moto |= u is 0xFD8E or 0xFE04;               // Motorola Solutions (RFSentinel)
                    raven |= Raven(u);
                }
            if (type is 0x06 or 0x07)
                for (int k = 0; k + 16 <= d.Length; k += 16)
                {
                    raven |= d.AsSpan(k, 12).SequenceEqual(BaseUuid) && d[k + 14] == 0 && d[k + 15] == 0 && Raven(d[k + 12] | d[k + 13] << 8);
                    var u128 = d.AsSpan(k, 16);
                    foreach (var fu in FlockUuid128) flockBatt |= u128.SequenceEqual(fu);
                    moto |= u128.SequenceEqual(MotoPttUuid128);
                }
        }
        if (company || service) m = m.Or(Vendor.Axon, company && service ? 80 : 60);
        if (name > 0) m = m.Or(Vendor.Flock, flockCid && name == 70 ? 80 : name);
        else if (flockCid) m = m.Or(Vendor.Flock, 40);
        if (flockBatt) m = m.Or(Vendor.Flock, 80);
        if (raven) m = m.Or(Vendor.FlockAudio, 80);
        if (drone) m = m.Or(Vendor.Drone, 90);
        if (glasses) m = m.Or(Vendor.Glasses, 70);
        if (moto) m = m.Or(Vendor.Motorola, 75);   // BLE radio signatures (PTT UUID, company id): an actual radio, alert strongly
        if (signal && !camera) m = m.Or(Vendor.Axon, 80);
        return m with { Signal = signal && !camera && m.Vendor == Vendor.Axon };
    }

    public static Match Ssid(string s)
    {
        Match m = default;
        if (s.Length >= 4 && s[0] == 'A' && s[1] == 'B' && s[2] is >= '2' and <= '4' && s[3] == '-') m = m.Or(Vendor.Axon, 80);
        if (s.StartsWith("AXON-", StringComparison.Ordinal)) m = m.Or(Vendor.Axon, 75);
        if (s.StartsWith("flock-", StringComparison.OrdinalIgnoreCase)) m = m.Or(Vendor.Flock, 88);
        return m;
    }

    public static Match Wifi(ulong bssid, string ssid)
    {
        Match a = Mac(bssid), b = Ssid(ssid);
        return b.Conf > a.Conf ? b : a;
    }
}

public sealed class Detector(Settings cfg)
{
    public const long HoldMs = 12000, CloseHoldMs = 5000;
    const int MaxTracks = 64;
    readonly Dictionary<ulong, Track> tracks = [];
    State state;

    public int AlertThreshold => cfg.Sensitivity switch { 0 => 75, 1 => 60, _ => 45 };
    public int CloseRssi => cfg.CloseRange switch { 0 => -55, 1 => -65, _ => -75 };

    public int Confidence(Match m)
    {
        if (m.Vendor == Vendor.Router) return cfg.RouterAlerts ? 80 : m.Conf;
        int v = m.Conf;
        if (cfg.Region == Region.Kansas)
            v += m.Vendor switch
            {
                Vendor.Axon or Vendor.WatchGuard or Vendor.DigitalAlly => 10,   // documented at Kansas agencies
                Vendor.ProVision => -15,                                        // mostly school buses
                Vendor.Zepcam => -35,                                           // European vendor
                _ => 0,
            };
        return Math.Clamp(v, 0, 95);
    }

    public bool Alerts(Track t)
    {
        if (t.IsCamera && !cfg.FlockAlerts) return false;
        int c = Confidence(t.Match);
        return c >= AlertThreshold && (c >= 75 || t.Hits >= 2);
    }

    bool Hidden(Track t, long now) => now - t.LastSeen > HoldMs || cfg.Ignored.Contains(t.Mac) || t.IsCamera && !cfg.FlockAlerts;

    public void Reset() { tracks.Clear(); state = State.Clear; }

    public void Observe(ulong mac, Match m, int rssi, string source, long now)
    {
        if (!m.Found || cfg.Ignored.Contains(mac)) return;
        if (tracks.TryGetValue(mac, out Track? t) && now - t.LastSeen > HoldMs) { tracks.Remove(mac); t = null; }
        if (t == null)
        {
            if (tracks.Count >= MaxTracks) tracks.Remove(tracks.Values.MinBy(x => x.LastSeen)!.Mac);
            tracks[mac] = t = new Track { Mac = mac, Rssi = rssi, Slow = rssi };
        }
        else
        {
            t.Rssi += 0.35f * (rssi - t.Rssi);
            t.Slow += 0.08f * (rssi - t.Slow);
        }
        if (m.Conf >= t.Match.Conf) t.Match = m;
        if (m.Signal)
        {
            if (now - t.SignalLast > 20000) t.SignalFirst = now;
            t.SignalLast = now;
        }
        t.Source = source;
        t.Hits++;
        t.LastSeen = now;
    }

    public List<Track> List(long now) => [.. tracks.Values.Where(t => !Hidden(t, now)).OrderByDescending(t => t.Rssi)];

    public Status Evaluate(long now)
    {
        var s = new Status();
        bool close = false;
        int possible = 0;
        foreach (Track t in tracks.Values.ToArray())
        {
            if (now - t.LastSeen > HoldMs || cfg.Ignored.Contains(t.Mac)) { tracks.Remove(t.Mac); continue; }
            if (t.IsCamera && !cfg.FlockAlerts) continue;
            if (!Alerts(t))
            {
                if (Confidence(t.Match) is var c && c > possible) { possible = c; s.Possible = t.Match.Vendor; }
                continue;
            }
            if (t.IsCamera) { if (s.Camera == null || t.Rssi > s.Camera.Rssi) s.Camera = t; continue; }
            int limit = state == State.Close ? CloseRssi - 6 : CloseRssi;       // stops flicker at the edge
            if (t.Hits >= 2 && t.Rssi >= limit && now - t.LastSeen <= CloseHoldMs) close = true;
            bool signal = t.SignalActive(now);                                  // outranks a merely stronger device
            if (s.Best == null || (signal != s.Signal ? signal : t.Rssi > s.Best.Rssi)) { s.Best = t; s.Signal = signal; }
        }
        s.State = s.Best == null ? State.Clear : close ? State.Close : State.Detected;
        state = s.State;
        return s;
    }

    public static int Level(float rssi) => (int)Math.Clamp((rssi + 95) * 2, 0, 100);
    public static int BeepInterval(State s, int level) => s switch { State.Clear => 0, State.Close => level >= 80 ? 140 : 220, _ => 1600 - 10 * level };
    /// <summary>Time between border flashes. Never under 170 ms: below three full flashes a second.</summary>
    public static int FlashInterval(int level) => 500 - 33 * Math.Clamp(level, 0, 100) / 10;

    /// <summary>A wide band in feet. Signal strength alone can't give a real distance.</summary>
    public static (int Near, int Far) DistanceBand(float rssi) =>
        ((int)Math.Clamp(3.28 * Math.Pow(10, (-59 - rssi) / 30), 5, 900), (int)Math.Clamp(3.28 * Math.Pow(10, (-50 - rssi) / 20), 10, 1000));
}
