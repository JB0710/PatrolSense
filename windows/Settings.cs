using System.IO;
using System.Text.Json;

namespace PatrolSense;

public sealed class Settings
{
    public Region Region { get; set; } = Region.Kansas;
    public int Sensitivity { get; set; } = 1;      // 0 low, 1 normal, 2 high
    public int CloseRange { get; set; } = 1;       // 0 near, 1 normal, 2 far
    public bool RouterAlerts { get; set; }
    public bool FlockAlerts { get; set; } = true;
    public bool UseWifi { get; set; } = true;
    public bool UseMic { get; set; } = true;
    public int Sound { get; set; } = 2;            // 0 off, 1 low, 2 high
    public int Border { get; set; } = 1;           // 0 off, 1 status colors, 2 red and blue
    public bool Night { get; set; }
    public bool Log { get; set; }
    public bool Pair { get; set; }                 // broadcast status + siren + time to the ESP32-DIV board
    public HashSet<ulong> Ignored { get; set; } = [];

    /// <summary>Beside the program when that folder is writable, so it stays portable.</summary>
    public static readonly string Folder = PickFolder();
    static string PathName => Path.Combine(Folder, "PatrolSense.settings.json");

    static string PickFolder()
    {
        string here = Path.GetDirectoryName(Environment.ProcessPath) ?? AppContext.BaseDirectory;
        try
        {
            string probe = Path.Combine(here, ".patrolsense-write-test");
            File.WriteAllText(probe, "");
            File.Delete(probe);
            return here;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            string local = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "PatrolSense");
            Directory.CreateDirectory(local);
            return local;
        }
    }

    public static Settings Load()
    {
        try
        {
            var s = JsonSerializer.Deserialize<Settings>(File.ReadAllText(PathName)) ?? new();
            s.Sensitivity = Math.Clamp(s.Sensitivity, 0, 2);
            s.CloseRange = Math.Clamp(s.CloseRange, 0, 2);
            s.Sound = Math.Clamp(s.Sound, 0, 2);
            s.Border = Math.Clamp(s.Border, 0, 2);
            return s;
        }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { return new(); }
    }

    public void Save()
    {
        try { File.WriteAllText(PathName, JsonSerializer.Serialize(this, new JsonSerializerOptions { WriteIndented = true })); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
    }
}

public static class EventLog
{
    static int last;
    static long at;
    public static string? Error { get; private set; }

    public static void Write(Status s, SirenKind siren, Detector d, long now)
    {
        int code = siren != SirenKind.None ? 4 : s.State != State.Clear ? (int)s.State + (s.Signal ? 8 : 0) : s.Camera != null ? 3 : 0;
        if (code == last && (code == 0 || now - at < 5000)) return;
        last = code;
        at = now;
        try
        {
            string dir = Path.Combine(Settings.Folder, "logs");
            Directory.CreateDirectory(dir);
            string file = Path.Combine(dir, $"patrolsense-{DateTime.Now:yyyy-MM}.csv");
            if (!File.Exists(file)) File.WriteAllText(file, "time,state,vendor,address,source,rssi_dbm,match_percent\r\n");
            string[] names = ["clear", "detected", "close", "camera", "siren"];
            Track? t = s.Shown;
            File.AppendAllText(file, $"{DateTime.Now:yyyy-MM-ddTHH:mm:ss},{names[code & 7]}," +
                (code == 4 ? $"{siren},,Microphone,," : t == null ? ",,,," : $"{t.Name(now)},{t.MacText},{t.Source},{(int)t.Rssi},{d.Confidence(t.Match)}") + "\r\n");
            Error = null;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Error = e.Message; }
    }
}
