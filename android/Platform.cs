// The only Android-specific code. Detection, the siren detector and every screen are shared
// with the Windows app and were checked on a PC. This file wires them to the phone's radios,
// microphone, speaker and screen. It listens only; it never transmits.
using Android.App;
using Android.Bluetooth;
using Android.Bluetooth.LE;
using Android.Content;
using Android.Content.PM;
using Android.Graphics;
using Android.Media;
using Android.Net.Wifi;
using Android.OS;
using Android.Provider;
using Android.Runtime;
using Android.Views;
using Environment = System.Environment;
using System.Text.Json;
using AWifi = Android.Net.Wifi;

namespace PatrolSense;

[Activity(Label = "PatrolSense", MainLauncher = true, Theme = "@android:style/Theme.Black.NoTitleBar.Fullscreen",
          ScreenOrientation = ScreenOrientation.FullUser, ConfigurationChanges = ConfigChanges.Orientation | ConfigChanges.ScreenSize | ConfigChanges.KeyboardHidden)]
public sealed partial class MainActivity : Activity, IHost
{
    Core core = null!;
    Ui ui = null!;
    PatrolView view = null!;
    readonly Handler loop = new(Looper.MainLooper!);

    BluetoothLeScanner? scanner;
    ScanBack? scanBack;
    WifiManager? wifi;
    WifiReceiver? wifiReceiver;
    AudioRecord? recorder;
    Thread? micThread;
    Thread? wifiThread;
    volatile bool running, micWanted;

    public bool BluetoothOn { get; private set; }
    public bool WifiOn { get; private set; }
    public bool MicOn { get; private set; }
    public string BluetoothNote { get; private set; } = "Starting";
    public string WifiNote { get; private set; } = "Starting";
    public string MicNote { get; private set; } = "Off";
    public string Version { get { try { return PackageManager!.GetPackageInfo(PackageName!, (PackageInfoFlags)0)!.VersionName ?? Ui.Version; } catch (Java.Lang.Exception) { return Ui.Version; } } }

    static readonly string[] Wanted =
    [
        Android.Manifest.Permission.BluetoothScan, Android.Manifest.Permission.BluetoothConnect,
        Android.Manifest.Permission.BluetoothAdvertise, Android.Manifest.Permission.AccessFineLocation,
        Android.Manifest.Permission.RecordAudio, Android.Manifest.Permission.PostNotifications,
    ];

    BluetoothLeAdvertiser? advertiser;
    AdvCallback? advCallback;
    bool advertising, serviceOn, bgAsked, pausedScan;
    byte advByte = 0xFF;
    long advAt;                 // when the current beacon was built, so its clock stays fresh

    protected override void OnCreate(Bundle? state)
    {
        base.OnCreate(state);
        Window?.AddFlags(WindowManagerFlags.KeepScreenOn);
        core = new Core(LoadSettings(), this);
        ui = new Ui(core);
        micWanted = core.Cfg.UseMic;
        view = new PatrolView(this, core, ui);
        SetContentView(view);
        GoImmersive();

        var missing = Wanted.Where(p => CheckSelfPermission(p) != Permission.Granted).ToArray();
        if (missing.Length > 0) RequestPermissions(missing, 1); else StartRadios();
    }
    const int ReqBackgroundLoc = 2;

    // kept name GoImmersive to avoid hiding Activity.Immersive
    public override void OnRequestPermissionsResult(int code, string[] permissions, [GeneratedEnum] Permission[] results)
    {
        if (code == ReqBackgroundLoc) return;   // background-location result; the radios are already running
        StartRadios();
    }

    // "Allow all the time" location, so Wi-Fi/BLE scanning keeps working with the screen off. Android 11+
    // won't grant it in the same prompt as the while-using grant, so it's requested on its own the first
    // time Run-in-background is switched on; the system then offers "Allow all the time".
    void RequestBackgroundLocation()
    {
        if (!OperatingSystem.IsAndroidVersionAtLeast(29)) return;   // pre-10: the foreground grant already covers background
        if (CheckSelfPermission(Android.Manifest.Permission.AccessFineLocation) != Permission.Granted) return;
        if (CheckSelfPermission(Android.Manifest.Permission.AccessBackgroundLocation) == Permission.Granted) return;
        try { RequestPermissions([Android.Manifest.Permission.AccessBackgroundLocation], ReqBackgroundLoc); } catch (Java.Lang.Exception) { }
    }

    void GoImmersive()
    {
        if (Window == null) return;
        Window.DecorView.SystemUiVisibility = (StatusBarVisibility)(SystemUiFlags.ImmersiveSticky | SystemUiFlags.HideNavigation | SystemUiFlags.Fullscreen | SystemUiFlags.LayoutStable | SystemUiFlags.LayoutFullscreen | SystemUiFlags.LayoutHideNavigation);
    }

    public override void OnWindowFocusChanged(bool has) { base.OnWindowFocusChanged(has); if (has) GoImmersive(); }

    protected override void OnResume()
    {
        base.OnResume();
        pausedScan = false;                 // cancel any pending background stop
        bool wasRunning = running;
        running = true;
        RegisterReceiver(wifiReceiver ??= new WifiReceiver(this), new IntentFilter(WifiManager.ScanResultsAvailableAction));
        RestartScan();   // no-op if the scan is still alive; starts one fresh scan if it was stopped
        StartWifi();     // (re)start the independent Wi-Fi scan thread
        if (!wasRunning) loop.Post(Step);   // keep a single Step loop; don't stack another on a quick resume
    }

    // A scan started while Location was off (or before a permission was granted) keeps returning nothing
    // even after the setting is fixed. Restarting it on resume recovers without the user relaunching the app.
    void RestartScan()
    {
        var manager = (BluetoothManager?)GetSystemService(BluetoothService);
        BluetoothAdapter? adapter = manager?.Adapter;
        if (scanBack == null || adapter == null) return;   // radios not set up yet; the permission callback starts them
        if (scanner != null) return;                       // already scanning (kept alive while paired/background). Restarting
                                                           // a healthy scan trips Android's "scanning too frequently" block,
                                                           // which kills results for ~30 s. A real teardown nulls scanner first.
        TryStartScan(adapter);
    }

    protected override void OnPause()
    {
        base.OnPause();
        core.Host.Save();
        try { UnregisterReceiver(wifiReceiver); } catch (Java.Lang.Exception) { }
        if (core.Cfg.Pair || core.Cfg.Background) return;   // paired or background mode: keep scanning and the loop alive (the service holds us up)
        // Don't stop the scan immediately: a quick app switch shouldn't stop+restart it (that trips Android's
        // "scanning too frequently" block). Stop only if we stay backgrounded past the timeout.
        pausedScan = true;
        loop.PostDelayed(() =>
        {
            if (!pausedScan) return;                        // resumed before the timeout fired
            running = false;
            try { scanner?.StopScan(scanBack); } catch (Java.Lang.Exception) { }
            scanner = null;
        }, 15000);
    }

    protected override void OnDestroy() { running = false; StopAdvertising(); StopPairService(); StopRadios(); base.OnDestroy(); }

    // ---- the 20-per-second update, like the Windows timer ----
    void Step()
    {
        if (!running) return;
        long now = Environment.TickCount64;
        ReadBluetoothState();
        core.Tick(now);
        if (core.Cfg.Pair) UpdateAdvertising(core.StatusByte); else StopAdvertising();
        if (core.Cfg.Pair || core.Cfg.Background) EnsureService(); else StopPairService();
        if (core.Cfg.Background && !bgAsked) { bgAsked = true; RequestBackgroundLocation(); }
        else if (!core.Cfg.Background) bgAsked = false;
        view.Time = now;
        view.Invalidate();
        loop.PostDelayed(Step, 50);
    }

    // ---- Bluetooth LE ----
    void StartRadios()
    {
        var manager = (BluetoothManager?)GetSystemService(BluetoothService);
        BluetoothAdapter? adapter = manager?.Adapter;
        if (adapter == null) { BluetoothNote = "No Bluetooth"; }
        else
        {
            scanBack = new ScanBack(this);
            TryStartScan(adapter);
        }
        wifi = (WifiManager?)ApplicationContext!.GetSystemService(WifiService);
        StartMic();
    }

    void TryStartScan(BluetoothAdapter adapter)
    {
        try
        {
            scanner = adapter.BluetoothLeScanner;
            if (adapter.State != Android.Bluetooth.State.On || scanner == null) { BluetoothNote = "Bluetooth is off"; return; }
            var settings = new ScanSettings.Builder()!.SetScanMode(Android.Bluetooth.LE.ScanMode.LowLatency)!.Build();
            scanner.StartScan(null, settings, scanBack);
            BluetoothNote = "Listening";
        }
        catch (Java.Lang.Exception e) { BluetoothNote = e.Message ?? "Bluetooth error"; }
    }

    void ReadBluetoothState()
    {
        var manager = (BluetoothManager?)GetSystemService(BluetoothService);
        BluetoothAdapter? adapter = manager?.Adapter;
        bool on = adapter is { State: Android.Bluetooth.State.On };
        if (on && scanner == null && adapter != null) TryStartScan(adapter);
        BluetoothOn = on && scanner != null && BluetoothNote == "Listening";
        if (!on) { BluetoothNote = "Bluetooth is off"; scanner = null; }
    }

    void StopRadios()
    {
        try { scanner?.StopScan(scanBack); } catch (Java.Lang.Exception) { }
        micWanted = false;
    }

    sealed class ScanBack(MainActivity owner) : ScanCallback
    {
        public override void OnScanResult(ScanCallbackType type, Android.Bluetooth.LE.ScanResult? result) => owner.OnAdvert(result);
        public override void OnBatchScanResults(IList<Android.Bluetooth.LE.ScanResult>? results) { if (results != null) foreach (var r in results) owner.OnAdvert(r); }
        public override void OnScanFailed(ScanFailure errorCode) => owner.ScanFailed(errorCode);
    }

    // Recover if Android rejects the scan. The common one is ScanningTooFrequently, where Android blocks
    // this app's scans for ~30 s; we null the handle, wait out the window, then start one fresh scan.
    void ScanFailed(ScanFailure code)
    {
        scanner = null;
        BluetoothNote = code == ScanFailure.ScanningTooFrequently ? "Bluetooth busy, retrying" : $"Scan error {code}";
        loop.PostDelayed(() => { if (running || core.Cfg.Pair || core.Cfg.Background) RestartScan(); },
                         code == ScanFailure.ScanningTooFrequently ? 31000 : 3000);
    }

    void OnAdvert(Android.Bluetooth.LE.ScanResult? result)
    {
        if (result?.Device?.Address == null) return;
        Interlocked.Increment(ref core.HeardTotal);
        // The board's pairing beacon: manufacturer data FF FF 'P' 'S' 'B' 'D' <status>.
        byte[]? board = result.ScanRecord?.GetManufacturerSpecificData(0xFFFF);
        if (board != null && board.Length >= 4 && board[0] == (byte)'P' && board[1] == (byte)'S' && board[2] == (byte)'B' && board[3] == (byte)'D')
        { core.BoardSeenMs = Environment.TickCount64; return; }
        byte[]? raw = result.ScanRecord?.GetBytes();
        if (raw == null) return;
        ulong mac = Mac(result.Device.Address);
        Match m = Signatures.Ble(mac, Sections(raw));
        if (m.Found) core.Found.Enqueue(new(mac, m, result.Rssi, "Bluetooth"));
    }

    // ---- companion pairing: advertise our status so the board can alert on it ----
    sealed class AdvCallback : AdvertiseCallback { }

    void UpdateAdvertising(byte status)
    {
        var manager = (BluetoothManager?)GetSystemService(BluetoothService);
        advertiser ??= manager?.Adapter?.BluetoothLeAdvertiser;
        if (advertiser == null) return;
        long nowMs = Java.Lang.JavaSystem.CurrentTimeMillis();
        if (advertising && status == advByte && nowMs - advAt < 30000) return;   // refresh the time at least every 30 s
        advByte = status;
        advAt = nowMs;
        advCallback ??= new AdvCallback();
        try { advertiser.StopAdvertising(advCallback); } catch (Java.Lang.Exception) { }
        try
        {
            // Local Unix seconds (offset for this phone's time zone), so the board can show local time
            // and age its 30-day log. FF FF 'P' 'S' 'C' 'O' <status> <localEpoch:4 LE>.
            long local = DateTimeOffset.Now.ToUnixTimeSeconds() + (long)DateTimeOffset.Now.Offset.TotalSeconds;
            byte[] md = [(byte)'P', (byte)'S', (byte)'C', (byte)'O', status,
                         (byte)local, (byte)(local >> 8), (byte)(local >> 16), (byte)(local >> 24)];
            var settings = new AdvertiseSettings.Builder()!.SetAdvertiseMode(AdvertiseMode.LowLatency)!.SetConnectable(false)!.SetTxPowerLevel(AdvertiseTx.PowerHigh)!.Build();
            var data = new AdvertiseData.Builder()!.AddManufacturerData(0xFFFF, md)!.Build();
            advertiser.StartAdvertising(settings, data, advCallback);
            advertising = true;
        }
        catch (Java.Lang.Exception e) { BluetoothNote = e.Message ?? "Advertise error"; }
    }

    void StopAdvertising()
    {
        if (advertising && advertiser != null && advCallback != null)
            try { advertiser.StopAdvertising(advCallback); } catch (Java.Lang.Exception) { }
        advertising = false;
        advByte = 0xFF;
    }

    void EnsureService()
    {
        if (serviceOn) return;
        var i = new Intent(this, typeof(SensorService));
        if (Build.VERSION.SdkInt >= BuildVersionCodes.O) StartForegroundService(i); else StartService(i);
        serviceOn = true;
    }

    void StopPairService()
    {
        if (!serviceOn) return;
        try { StopService(new Intent(this, typeof(SensorService))); } catch (Java.Lang.Exception) { }
        serviceOn = false;
    }

    static ulong Mac(string address)
    {
        ulong m = 0;
        foreach (string part in address.Split(':')) m = m << 8 | Convert.ToByte(part, 16);
        return m;
    }

    // Splits a raw advertisement into its (type, data) fields, the shape Signatures.Ble wants.
    static IEnumerable<(byte Type, byte[] Data)> Sections(byte[] raw)
    {
        for (int i = 0; i + 1 < raw.Length;)
        {
            int len = raw[i];
            if (len == 0 || i + 1 + len > raw.Length) break;
            byte type = raw[i + 1];
            var data = new byte[len - 1];
            Array.Copy(raw, i + 2, data, 0, len - 1);
            yield return (type, data);
            i += 1 + len;
        }
    }

    // ---- Wi-Fi: access points only, same as the Windows version. Android throttles these scans. ----
    sealed class WifiReceiver(MainActivity owner) : BroadcastReceiver
    {
        public override void OnReceive(Context? context, Intent? intent) => owner.ReadWifi();
    }

    void WifiScan()
    {
        if (!core.Cfg.UseWifi) { WifiOn = false; WifiNote = "Off"; return; }
        if (wifi == null || !wifi.IsWifiEnabled) { WifiOn = false; WifiNote = "Wi-Fi is off"; return; }
        if (CheckSelfPermission(Android.Manifest.Permission.AccessFineLocation) != Permission.Granted) { WifiOn = false; WifiNote = "Allow Location"; return; }
        try { wifi.StartScan(); ReadWifi(); } catch (Java.Lang.Exception) { }
    }

    // ScanResult.Ssid is deprecated on API 33+ and comes back blank on newer phones (e.g. Android 15),
    // which silently breaks SSID matches (AB3-, AXON-, Flock-). getWifiSsid() is the current path.
    static string SsidOf(AWifi.ScanResult r)
    {
        string s = "";
        if (OperatingSystem.IsAndroidVersionAtLeast(33) && r.WifiSsid != null) s = r.WifiSsid.ToString() ?? "";
        if (s.Length == 0) s = r.Ssid ?? "";
        return s.Trim('"');
    }

    void ReadWifi()
    {
        if (wifi == null || !core.Cfg.UseWifi) return;
        try
        {
            foreach (AWifi.ScanResult r in wifi.ScanResults)
            {
                Interlocked.Increment(ref core.HeardTotal);
                ulong mac = Mac(r.Bssid ?? "00:00:00:00:00:00");
                Match m = Signatures.Wifi(mac, SsidOf(r));
                if (m.Found) core.Found.Enqueue(new(mac, m, r.Level, "Wi-Fi"));
            }
            WifiOn = true;
            WifiNote = "Scanning";
        }
        catch (Java.Lang.Exception) { WifiOn = false; }
    }

    // Wi-Fi scanning runs on its own thread so detection never depends on the microphone being on.
    void StartWifi()
    {
        if (wifiThread == null || !wifiThread.IsAlive)
        {
            wifiThread = new Thread(WifiLoop) { IsBackground = true, Name = "WiFi" };
            wifiThread.Start();
        }
    }

    void WifiLoop()
    {
        while (running || core.Cfg.Pair || core.Cfg.Background)
        {
            WifiScan();            // self-gates on UseWifi / Wi-Fi radio / Location
            Thread.Sleep(1500);    // Android throttles scans anyway; this also keeps the status note fresh
        }
    }

    // ---- microphone for sirens. Sound is examined as it arrives and never stored or sent. ----
    void StartMic()
    {
        micWanted = core.Cfg.UseMic;
        core.Ear.OwnTone = AndroidSound.IsPlaying;
        micThread ??= new Thread(MicLoop) { IsBackground = true, Name = "Microphone" };
        if (!micThread.IsAlive) micThread.Start();
    }

    void MicLoop()
    {
        while (running || micWanted)
        {
            if (micWanted && core.Cfg.UseMic && CheckSelfPermission(Android.Manifest.Permission.RecordAudio) == Permission.Granted)
            {
                try { Record(); }
                catch (Java.Lang.Exception e) { MicNote = e.Message ?? "Microphone error"; }
                core.Ear.Reset();
            }
            else { MicNote = core.Cfg.UseMic ? "Allow microphone" : "Off"; MicOn = false; }
            Thread.Sleep(400);
            micWanted = core.Cfg.UseMic;
        }
    }

    void Record()
    {
        int min = AudioRecord.GetMinBufferSize(SirenDetector.Rate, ChannelIn.Mono, Encoding.Pcm16bit);
        int size = Math.Max(min, SirenDetector.Rate);
        recorder = new AudioRecord(AudioSource.Mic, SirenDetector.Rate, ChannelIn.Mono, Encoding.Pcm16bit, size);
        if (recorder.State != Android.Media.State.Initialized) { MicNote = "Microphone busy"; recorder.Release(); return; }
        var shorts = new short[2048];
        var floats = new float[2048];
        recorder.StartRecording();
        MicNote = "Listening";
        try
        {
            while (running && core.Cfg.UseMic && CheckSelfPermission(Android.Manifest.Permission.RecordAudio) == Permission.Granted)
            {
                int n = recorder.Read(shorts, 0, shorts.Length);
                if (n <= 0) { MicOn = false; continue; }
                bool any = false;
                for (int i = 0; i < n; i++) { floats[i] = shorts[i] / 32768f; if (shorts[i] != 0) any = true; }
                MicOn = any;
                if (any) core.Ear.Feed(floats.AsSpan(0, n));
            }
        }
        finally { recorder.Stop(); recorder.Release(); recorder = null; }
    }

    // ---- IHost: the small things the shared code asks the phone to do ----
    public (int Percent, bool Charging) Battery
    {
        get
        {
            Intent? i = RegisterReceiver(null, new IntentFilter(Intent.ActionBatteryChanged));
            int level = i?.GetIntExtra(BatteryManager.ExtraLevel, -1) ?? -1, scale = i?.GetIntExtra(BatteryManager.ExtraScale, 100) ?? 100;
            int plugged = i?.GetIntExtra(BatteryManager.ExtraPlugged, 0) ?? 0;
            return level < 0 ? (-1, false) : (level * 100 / Math.Max(1, scale), plugged != 0);
        }
    }

    public void Play(Tone tone, int volume) => AndroidSound.Play(tone, volume);
    public void Exit() { StopRadios(); FinishAffinity(); Java.Lang.JavaSystem.Exit(0); }

    public bool Fix(string feature)
    {
        string? action = feature switch
        {
            "bluetooth" when !BluetoothOn => Android.Provider.Settings.ActionBluetoothSettings,
            "wifi" when WifiNote == "Allow Location" => Android.Provider.Settings.ActionLocationSourceSettings,
            "wifi" when !WifiOn => Android.Provider.Settings.ActionWifiSettings,
            "mic" when MicNote == "Allow microphone" => Android.Provider.Settings.ActionApplicationDetailsSettings,
            _ => null,
        };
        if (action == null) return false;
        var intent = new Intent(action);
        if (action == Android.Provider.Settings.ActionApplicationDetailsSettings) intent.SetData(Android.Net.Uri.Parse("package:" + PackageName));
        try { StartActivity(intent); } catch (Java.Lang.Exception) { return false; }
        return true;
    }

    string LogPath => System.IO.Path.Combine(GetExternalFilesDir(null)?.AbsolutePath ?? FilesDir!.AbsolutePath, $"patrolsense-{DateTime.Now:yyyy-MM}.csv");

    public void Log(string line)
    {
        try
        {
            string path = LogPath;
            if (!System.IO.File.Exists(path)) System.IO.File.WriteAllText(path, "time,state,vendor,address,source,rssi_dbm,match_percent\r\n");
            System.IO.File.AppendAllText(path, line + "\r\n");
        }
        catch (Exception) { }
    }

    public void ShareLog()
    {
        try
        {
            string path = LogPath;
            if (!System.IO.File.Exists(path)) { Play(Tone.Chime, core.Cfg.Sound); return; }
            if (!OperatingSystem.IsAndroidVersionAtLeast(29)) return;          // older phones: nothing to share cleanly
            var values = new ContentValues();
            values.Put(MediaStore.IMediaColumns.DisplayName, $"patrolsense-{DateTime.Now:yyyy-MM-dd-HHmm}.csv");
            values.Put(MediaStore.IMediaColumns.MimeType, "text/csv");
            Android.Net.Uri? uri = ContentResolver!.Insert(MediaStore.Downloads.ExternalContentUri!, values);
            if (uri == null) return;
            using (System.IO.Stream? os = ContentResolver.OpenOutputStream(uri))
            using (System.IO.FileStream fs = System.IO.File.OpenRead(path))
                if (os != null) fs.CopyTo(os);
            var share = new Intent(Intent.ActionSend).SetType("text/csv")!.PutExtra(Intent.ExtraStream, uri)!.AddFlags(ActivityFlags.GrantReadUriPermission);
            StartActivity(Intent.CreateChooser(share, "Share PatrolSense log"));
        }
        catch (Java.Lang.Exception) { }
        catch (Exception) { }
    }

    // ---- settings saved beside the app, as JSON ----
    string SettingsPath => System.IO.Path.Combine(FilesDir!.AbsolutePath, "settings.json");

    Settings LoadSettings()
    {
        try { return JsonSerializer.Deserialize<SavedSettings>(System.IO.File.ReadAllText(SettingsPath))?.ToSettings() ?? new(); }
        catch (Exception) { return new(); }
    }

    public void Save()
    {
        try { System.IO.File.WriteAllText(SettingsPath, JsonSerializer.Serialize(SavedSettings.From(core.Cfg))); }
        catch (Exception) { }
    }

    // Settings has fields, which System.Text.Json skips, so copy through a small record.
    sealed record SavedSettings(int Region, int Sensitivity, int CloseRange, int Sound, int Border, bool RouterAlerts, bool FlockAlerts, bool UseWifi, bool UseMic, bool Night, bool Log, bool Pair, bool Background, ulong[] Ignored)
    {
        public static SavedSettings From(Settings c) => new((int)c.Region, c.Sensitivity, c.CloseRange, c.Sound, c.Border, c.RouterAlerts, c.FlockAlerts, c.UseWifi, c.UseMic, c.Night, c.Log, c.Pair, c.Background, [.. c.Ignored]);
        public Settings ToSettings() => new() { Region = (Region)Region, Sensitivity = Sensitivity, CloseRange = CloseRange, Sound = Sound, Border = Border, RouterAlerts = RouterAlerts, FlockAlerts = FlockAlerts, UseWifi = UseWifi, UseMic = UseMic, Night = Night, Log = Log, Pair = Pair, Background = Background, Ignored = [.. Ignored] };
    }
}

// Foreground service: keeps the app alive and unthrottled while paired or in Run-in-background mode, so
// it keeps scanning (and, when paired, advertising) with the screen off. It holds no logic; the loop works.
[Service(ForegroundServiceType = ForegroundService.TypeConnectedDevice | ForegroundService.TypeLocation | ForegroundService.TypeMicrophone, Exported = false)]
public sealed class SensorService : Service
{
    const string Channel = "patrolsense.pairing";
    public override IBinder? OnBind(Intent? intent) => null;

    public override StartCommandResult OnStartCommand(Intent? intent, StartCommandFlags flags, int startId)
    {
        var mgr = (NotificationManager?)GetSystemService(NotificationService);
        if (Build.VERSION.SdkInt >= BuildVersionCodes.O)
            mgr?.CreateNotificationChannel(new NotificationChannel(Channel, "Background scanning", NotificationImportance.Low));
        var tap = PendingIntent.GetActivity(this, 0, new Intent(this, typeof(MainActivity)), PendingIntentFlags.Immutable | PendingIntentFlags.UpdateCurrent);
        var n = new Notification.Builder(this, Channel)
            .SetContentTitle("PatrolSense running")!
            .SetContentText("Scanning for nearby equipment")!
            .SetSmallIcon(Android.Resource.Drawable.IcMenuCompass)!
            .SetContentIntent(tap)!
            .SetOngoing(true)!
            .Build();
        if (Build.VERSION.SdkInt >= BuildVersionCodes.Q)
        {
            // Claim only the service types whose runtime permission is granted, or Android 14+ throws on start.
            var type = ForegroundService.TypeConnectedDevice;
            if (OperatingSystem.IsAndroidVersionAtLeast(30) && CheckSelfPermission(Android.Manifest.Permission.RecordAudio) == Permission.Granted) type |= ForegroundService.TypeMicrophone;
            if (CheckSelfPermission(Android.Manifest.Permission.AccessFineLocation) == Permission.Granted) type |= ForegroundService.TypeLocation;
            StartForeground(7, n, type);
        }
        else
            StartForeground(7, n);
        return StartCommandResult.Sticky;
    }

    public override void OnTaskRemoved(Intent? rootIntent) { StopSelf(); base.OnTaskRemoved(rootIntent); }
}

// The screen. Scales layout units to pixels, draws through Android's Canvas, and turns taps into actions.
public sealed class PatrolView : View, IDraw
{
    readonly Core core;
    readonly Ui ui;
    readonly Paint fill = new() { AntiAlias = true };
    readonly Paint stroke = new() { AntiAlias = true };
    readonly Paint text = new() { AntiAlias = true };
    Canvas canvas = null!;
    float scale, insetL, insetT, insetR, insetB;
    public long Time;

    public PatrolView(Context c, Core core, Ui ui) : base(c)
    {
        this.core = core; this.ui = ui;
        stroke.SetStyle(Paint.Style.Stroke!);
        text.SetTypeface(Typeface.Create("sans-serif", TypefaceStyle.Normal));
    }

    public override WindowInsets OnApplyWindowInsets(WindowInsets insets)
    {
        if (OperatingSystem.IsAndroidVersionAtLeast(30))
        {
            var bars = insets.GetInsets(WindowInsets.Type.SystemBars() | WindowInsets.Type.DisplayCutout());
            (insetL, insetT, insetR, insetB) = (bars.Left, bars.Top, bars.Right, bars.Bottom);
        }
        else (insetL, insetT, insetR, insetB) = (insets.StableInsetLeft, insets.StableInsetTop, insets.StableInsetRight, insets.StableInsetBottom);
        return base.OnApplyWindowInsets(insets);
    }

    protected override void OnDraw(Canvas c)
    {
        canvas = c;
        scale = Ui.Scale(Width, Height);
        c.Save();
        c.Scale(scale, scale);
        ui.Draw(this, Width / scale, Height / scale, insetL / scale, insetT / scale, insetR / scale, insetB / scale, Time == 0 ? Environment.TickCount64 : Time);
        c.Restore();
    }

    public override bool OnTouchEvent(MotionEvent? e)
    {
        if (e?.Action == MotionEventActions.Down) { ui.Tap(e.GetX() / scale, e.GetY() / scale, Environment.TickCount64); Invalidate(); PerformClick(); }
        return true;
    }

    public override bool PerformClick() { base.PerformClick(); return true; }

    static Color C(uint c) => new((byte)(c >> 16), (byte)(c >> 8), (byte)c, (byte)(c >> 24));

    public void Box(float x, float y, float w, float h, float radius, uint color) { fill.Color = C(color); canvas.DrawRoundRect(x, y, x + w, y + h, radius, radius, fill); }
    public void Frame(float x, float y, float w, float h, float thickness, uint color) { stroke.Color = C(color); stroke.StrokeWidth = thickness; canvas.DrawRect(x + thickness / 2, y + thickness / 2, x + w - thickness / 2, y + h - thickness / 2, stroke); }
    public void Disc(float x, float y, float r, uint color) { fill.Color = C(color); canvas.DrawCircle(x, y, r, fill); }
    public void Ring(float x, float y, float r, float thickness, uint color) { stroke.Color = C(color); stroke.StrokeWidth = thickness; canvas.DrawCircle(x, y, r, stroke); }
    public void Line(float x1, float y1, float x2, float y2, float thickness, uint color) { stroke.Color = C(color); stroke.StrokeWidth = thickness; canvas.DrawLine(x1, y1, x2, y2, stroke); }

    public void Slice(float x, float y, float r, float from, float sweep, uint color)
    {
        fill.Color = C(color);
        using var path = new Android.Graphics.Path();
        path.MoveTo(x, y);
        path.AddArc(x - r, y - r, x + r, y + r, from - 90, sweep);       // Android measures from 3 o'clock; our angles are from 12
        path.Close();
        canvas.DrawPath(path, fill);
    }

    public void Text(string s, float x, float y, float size, uint color, Align align = Align.Left, bool bold = false)
    {
        text.Color = C(color);
        text.TextSize = size;
        text.FakeBoldText = bold;
        text.TextAlign = align == Align.Left ? Paint.Align.Left : align == Align.Center ? Paint.Align.Center : Paint.Align.Right;
        canvas.DrawText(s, x, y + size * 0.35f, text);
    }

    float IDraw.Width(string s, float size, bool bold) { text.TextSize = size; text.FakeBoldText = bold; return text.MeasureText(s); }
}

// Short tones built in memory, like the Windows version. No sound files to ship.
static class AndroidSound
{
    static readonly Dictionary<Tone, short[]> pcm = new()
    {
        [Tone.Beep] = Make((1250, 90)),
        [Tone.Close] = Make((1750, 90)),
        [Tone.Chime] = Make((880, 130), (1320, 200)),
    };
    static long playedAt = long.MinValue / 2;

    /// <summary>True for a pitch PatrolSense itself is making, so it can't mistake its own beeps for a siren.</summary>
    public static bool IsPlaying(double hz) => Environment.TickCount64 - Interlocked.Read(ref playedAt) < 800
        && (Math.Abs(hz - 1250) < 75 || Math.Abs(hz - 1750) < 75 || Math.Abs(hz - 880) < 75 || Math.Abs(hz - 1320) < 75);

    static short[] Make(params (int Hz, int Ms)[] notes)
    {
        const int rate = 44100;
        var data = new List<short>();
        foreach (var (hz, ms) in notes)
        {
            int n = rate * ms / 1000;
            for (int i = 0; i < n; i++)
            {
                double edge = Math.Min(1, Math.Min(i, n - i) / (rate * 0.006));
                double t = 2 * Math.PI * hz * i / rate;
                data.Add((short)(26000 * edge * (0.8 * Math.Sin(t) + 0.2 * Math.Sin(2 * t))));
            }
        }
        return [.. data];
    }

    public static void Play(Tone tone, int volume)
    {
        if (volume <= 0) return;
        Interlocked.Exchange(ref playedAt, Environment.TickCount64);
        try
        {
            short[] data = pcm[tone];
            var track = new AudioTrack.Builder()
                .SetAudioAttributes(new AudioAttributes.Builder()!.SetUsage(AudioUsageKind.Alarm)!.SetContentType(AudioContentType.Sonification)!.Build()!)
                .SetAudioFormat(new AudioFormat.Builder()!.SetEncoding(Encoding.Pcm16bit)!.SetSampleRate(44100)!.SetChannelMask(ChannelOut.Mono)!.Build()!)
                .SetBufferSizeInBytes(data.Length * 2)
                .SetTransferMode(AudioTrackMode.Static)
                .Build();
            track.Write(data, 0, data.Length);
            track.SetVolume(volume == 1 ? 0.25f : 1f);
            track.Play();
            new Handler(Looper.MainLooper!).PostDelayed(() => { try { track.Release(); } catch (Java.Lang.Exception) { } }, 700);
        }
        catch (Java.Lang.Exception) { }
    }
}
