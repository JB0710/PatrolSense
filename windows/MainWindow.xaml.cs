using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;

namespace PatrolSense;

public partial class MainWindow : Window
{
    enum Page { Radar, List, Setup, Kansas }

    readonly Settings cfg;
    readonly Detector detector;
    readonly Radio? radio;
    readonly Sound? sound;
    readonly Microphone? mic;
    readonly Companion companion = new();
    readonly SirenDetector demoEar = new();
    readonly SirenVoice demoWail = new(0.3), demoYelp = new(3.2);
    readonly Random demoNoise = new();
    readonly float[] demoSound = new float[SirenDetector.Rate * 3 / 10];
    SirenKind siren;
    float sirenLevel;
    Trend sirenTrend;
    long dismissedUntil, exitAskedAt = long.MinValue / 2;
    readonly DispatcherTimer timer = new(DispatcherPriority.Render) { Interval = TimeSpan.FromMilliseconds(50) };
    readonly Rectangle[] cells = new Rectangle[24];
    Status status = new();
    Page page = Page.Radar;
    bool muted, demo, hadCamera, flashSwap, portrait;
    long demoStart, demoAt, beepAt, flashAt, slowAt, heardAt, heardBefore, frameAt;
    int heard;

    static SolidColorBrush Hex(string s) { var b = new SolidColorBrush((Color)ColorConverter.ConvertFromString(s)); b.Freeze(); return b; }
    static readonly Brush Green = Hex("#12814A"), Violet = Hex("#7434CC"), Amber = Hex("#FFB01A"), Red = Hex("#D9182A"), Blue = Hex("#1E5BFF"), Grey = Hex("#4A5B6E"),
        Ink = Hex("#F2F7FC"), Dark = Hex("#071426"), Dim = Hex("#A3BCD2"), Off = Hex("#1B3A5C"), Card = Hex("#0F2540"), CardUp = Hex("#19385C"), Cyan = Hex("#5AD2EB"), Lilac = Hex("#C486FF");

    public MainWindow() : this(Settings.Load(), true) { }

    MainWindow(Settings settings, bool live)
    {
        InitializeComponent();
        VersionLabel.Text = GetType().Assembly.GetName().Version is { } v ? $"v{v.Major}.{v.Minor}.{v.Build}" : "";
        cfg = settings;
        detector = new Detector(cfg);
        for (int i = 0; i < cells.Length; i++) MatchBar.Children.Add(cells[i] = new Rectangle { Margin = new Thickness(2, 0, 2, 0), RadiusX = 4, RadiusY = 4 });
        BuildAgencies();
        ShowPage(Page.Radar);
        SizeChanged += (_, e) => Arrange(e.NewSize.Height > e.NewSize.Width);
        if (!live) return;

        radio = new Radio { UseWifi = cfg.UseWifi };
        sound = new Sound();
        mic = new Microphone { Enabled = cfg.UseMic };
        radio.Start();
        mic.Start();
        timer.Tick += (_, _) => Tick(Environment.TickCount64);
        timer.Start();
        CompositionTarget.Rendering += OnFrame;
        SetThreadExecutionState(0x80000003);            // keep the screen and system awake while running
        Closed += (_, _) => { CompositionTarget.Rendering -= OnFrame; radio.Dispose(); mic.Dispose(); companion.Dispose(); SetThreadExecutionState(0x80000000); };
        KeyDown += OnKey;
    }

    // ---------------------------------------------------------------- loop

    void Tick(long now)
    {
        while (radio!.Found.TryDequeue(out Sighting s)) if (!demo) detector.Observe(s.Mac, s.Match, s.Rssi, s.Source, now);
        if (demo) RunDemo(now);
        status = detector.Evaluate(now);
        SirenDetector ear = demo ? demoEar : mic!.Siren;
        siren = cfg.UseMic && now >= dismissedUntil ? ear.Kind : SirenKind.None;
        sirenLevel = ear.Level;
        sirenTrend = ear.Trend;
        if (status.Shown == null && siren == SirenKind.None) muted = false;     // mute lasts for one encounter
        // Companion: broadcast our status (siren flag + proximity) and time to the board, if paired.
        byte companionStatus = (byte)((int)status.State | (status.Camera != null ? 4 : 0)
            | (status.Shown?.Match.Vendor == Vendor.Drone ? 8 : 0) | (siren != SirenKind.None ? 16 : 0));
        if (cfg.Pair) companion.Update(companionStatus); else companion.Stop();
        Alerts(now);
        if (cfg.Log && !demo) EventLog.Write(status, siren, detector, now);
        if (now - heardAt >= 1000)
        {
            long total = Interlocked.Read(ref radio.Heard);
            heard = heardAt == 0 ? 0 : (int)((total - heardBefore) * 1000 / (now - heardAt));
            heardBefore = total;
            heardAt = now;
        }
        if (now - slowAt >= 200)
        {
            slowAt = now;
            Refresh(now, radio.BluetoothOn, radio.WifiOn, mic!.On);
        }
    }

    void OnFrame(object? sender, EventArgs e)
    {
        long now = Environment.TickCount64;
        if (page != Page.Radar || now - frameAt < 30) return;       // about 30 frames a second, to spare the battery
        frameAt = now;
        Radar.Time = now;
        Radar.InvalidateVisual();
    }

    void Alerts(long now)
    {
        Track? t = status.Shown;
        int level = t == null ? 0 : Detector.Level(t.Rssi);
        bool heardSiren = siren != SirenKind.None;
        if (heardSiren) level = Math.Max(level, 50 + (int)sirenLevel / 2);
        int gap = heardSiren ? 350 : Detector.BeepInterval(status.State, level);
        if (gap > 0 && !muted && now - beepAt >= gap)
        {
            beepAt = now;
            if (heardSiren || status.State == State.Close) sound!.Close(cfg.Sound); else sound!.Beep(cfg.Sound);
        }
        if (status.Camera != null && !hadCamera && status.State == State.Clear && !heardSiren && !muted) sound!.Chime(cfg.Sound);
        hadCamera = status.Camera != null;

        if (t == null && !heardSiren || cfg.Border == 0) { Flash.Visibility = Visibility.Collapsed; return; }
        if (now - flashAt >= Detector.FlashInterval(level)) { flashAt = now; flashSwap = !flashSwap; }
        DrawFlash(level);
    }

    void DrawFlash(int level)
    {
        Flash.Visibility = Visibility.Visible;
        bool redBlue = cfg.Border == 2 && (status.State != State.Clear || siren != SirenKind.None);
        Flash.BorderBrush = redBlue ? (flashSwap ? Red : Blue) : BannerColor();
        Flash.Opacity = redBlue ? 0.55 + 0.45 * level / 100 : flashSwap ? 0.6 + 0.4 * level / 100 : 0.08;
    }

    Brush BannerColor() => siren != SirenKind.None ? Red : status.State switch { State.Close => Red, State.Detected => Amber, _ => status.Camera != null ? Violet : Green };

    // Plays a police car whose light bar comes on, a Flock camera, then a siren, through the real detection path.
    void RunDemo(long now)
    {
        if (now - demoAt < 300) return;
        demoAt = now;
        long t = (now - demoStart) % 78000;
        for (int i = 0; i < demoSound.Length; i++) demoSound[i] = (demoNoise.NextSingle() - 0.5f) * 0.01f;
        if (t is > 54000 and < 63000) demoWail.Add(demoSound, 0.05f);
        if (t is >= 63000 and < 68000) demoYelp.Add(demoSound, 0.15f);
        demoEar.Feed(demoSound);
        if (t is > 41000 and < 51000) detector.Observe(0xB41E52DE4002, Signatures.Mac(0xB41E52DE4002), (int)(-58 - 30 * Math.Abs(t - 46000) / 5000.0), "Demo", now);
        if (t is >= 3000 and <= 27000) detector.Observe(0x0025DFDE4001, Signatures.Mac(0x0025DFDE4001) with { Signal = t is > 9000 and < 21000 }, (int)(-48 - 44 * Math.Abs(t - 15000) / 12000.0), "Demo", now);
    }

    // ---------------------------------------------------------------- drawing

    void Refresh(long now, bool bt, bool wifi, bool listening)
    {
        bool on = demo || bt;                       // most of this equipment is only heard over Bluetooth
        Track? t = status.Shown;
        List<Track> all = detector.List(now);

        bool heardSiren = siren != SirenKind.None, idle = !on && t == null && !heardSiren;
        // Hide the banner entirely when nothing is in range, and reclaim its row so the radar grows.
        bool clear = !idle && !heardSiren && !status.Signal && status.State == State.Clear && status.Camera == null;
        Banner.Visibility = clear ? Visibility.Collapsed : Visibility.Visible;
        BannerRow.Height = clear ? new GridLength(0) : new GridLength(98);
        Banner.Background = idle ? Grey : BannerColor();
        Brush fg = !idle && !heardSiren && status.State == State.Detected ? Dark : Ink;
        // Name the device in range (color still shows proximity: red close, amber detected), matching the DIV and Android.
        (BannerText.Text, BannerIcon.Text) = heardSiren ? ("SIREN HEARD", "\uE7BA") : status.Signal ? ("EMERGENCY VEHICLE", "\uE7BA") : idle ? (wifi ? "BLUETOOTH OFF" : "NOT LISTENING", "\uE7BA")
            : status.Best is Track b ? (Signatures.Name(b.Match.Vendor).ToUpperInvariant(), b.Match.Vendor == Vendor.Drone ? "\uE709" : "\uE804")
            : status.Camera != null ? ("FLOCK CAMERA", "\uE722")
            : ("CLEAR", "\uE73E");
        BannerNote.Text = heardSiren ? portrait ? "" : "check your mirrors" : status.Signal ? portrait ? "" : "lights may be on" : idle ? wifi ? "Wi-Fi only, most equipment missed" : radio?.BluetoothNote ?? "Bluetooth is off" : t == null ? "nothing heard" : "";
        BannerNote.Visibility = BannerNote.Text == "" ? Visibility.Collapsed : Visibility.Visible;
        BannerText.Foreground = BannerIcon.Foreground = BannerNote.Foreground = fg;

        DemoChip.Visibility = demo ? Visibility.Visible : Visibility.Collapsed;
        LogChip.Visibility = cfg.Log && !portrait ? Visibility.Visible : Visibility.Collapsed;
        LogChip.Text = EventLog.Error == null ? "LOG" : "LOG FAILED";
        RegionChip.Text = portrait ? "" : cfg.Region == Region.Kansas ? "Kansas" : "All US";
        MicIcon.Foreground = listening ? Cyan : cfg.UseMic ? Amber : Off;
        BtIcon.Foreground = bt ? Cyan : Red;
        WifiIcon.Foreground = wifi ? Cyan : cfg.UseWifi ? Amber : Off;
        bool asking = now - exitAskedAt < 4000;
        ExitButton.Content = asking ? "Sure?" : "Exit";
        ExitButton.Background = asking ? Red : Card;
        Clock.Text = DateTime.Now.ToString("h:mm");
        DrawBattery();

        if (page == Page.Radar) DrawRadar(t, all, on, now);
        else if (page == Page.List) DrawList(all, now);
        else if (page == Page.Setup && now % 1000 < 220) BuildTiles();
    }

    void DrawRadar(Track? t, List<Track> all, bool on, long now)
    {
        Radar.Items = [.. all.Select(x => (x, detector.Alerts(x), !x.IsCamera && x.Rssi >= detector.CloseRssi))];
        Radar.Live = on;
        TrendText.Text = (t?.Trend ?? Trend.Unknown) switch { Trend.Closing => "Closing", Trend.Leaving => "Leaving", Trend.Steady => "Steady", _ => "–" };
        TrendText.Foreground = t?.Trend == Trend.Closing ? Amber : Ink;
        SignalText.Text = t == null ? "–" : $"{(int)t.Rssi}".Replace('-', '−');
        TrackedText.Text = $"{all.Count}";
        HeardText.Text = $"{heard}";
        int conf = t == null ? 0 : detector.Confidence(t.Match);
        NameText.Text = t != null ? t.Name(now) : status.Possible != Vendor.None ? $"Possible: {Signatures.Name(status.Possible)}" : "Nothing detected";
        NameText.Foreground = t == null ? Dim : Ink;
        DetailText.Text = t == null && !on ? "Turn on Bluetooth in Windows to start listening." : t == null ? "Clear means nothing was heard, not that no police are near." : status.Signal ? $"{t.Source}. A light bar or other trigger went off." : status.Best != null && status.Camera != null ? $"{t.Source}. Also nearby: {Signatures.Name(status.Camera.Match.Vendor)}" : t.Source;
        MatchText.Text = t == null ? "" : $"{conf}% match";
        for (int i = 0; i < cells.Length; i++) cells[i].Fill = i < Math.Round(conf * cells.Length / 100.0) ? BannerColor() : Off;
        Distance.Band = t == null ? null : Detector.DistanceBand(t.Rssi);
        Distance.Fill = BannerColor();
        Distance.InvalidateVisual();
        DistanceText.Text = Distance.Band is var (near, far) ? $"Rough distance: {near} to {far} ft" : "Rough distance";
        if (siren != SirenKind.None)            // a siren outranks everything else on this page
        {
            TrendText.Text = sirenTrend switch { Trend.Closing => "Louder", Trend.Leaving => "Fading", _ => "Steady" };
            TrendText.Foreground = sirenTrend == Trend.Closing ? Amber : Ink;
            NameText.Text = siren == SirenKind.Yelp ? "Siren, fast yelp" : "Siren, slow wail";
            NameText.Foreground = Ink;
            DetailText.Text = t == null ? "Heard by the microphone. It can't tell the direction." : $"Heard by the microphone. Also nearby: {t.Name(now)}";
            MatchText.Text = "";
            for (int i = 0; i < cells.Length; i++) cells[i].Fill = i < Math.Round(sirenLevel * cells.Length / 100.0) ? Red : Off;
            if (t == null) DistanceText.Text = "No distance for sound alone";
        }
        MuteButton.Content = IconText(cfg.Sound == 0 ? "\uE74F" : muted ? "\uE74F" : "\uE767", cfg.Sound == 0 ? "Sound off" : muted ? "Muted" : "Mute", muted ? Dark : Ink);
        MuteButton.Background = muted ? Amber : CardUp;
        IgnoreButton.Content = IconText("\uE711", siren != SirenKind.None ? "Dismiss 1 min" : "Ignore this", Ink);
        IgnoreButton.IsEnabled = t != null || siren != SirenKind.None;
    }

    static StackPanel IconText(string icon, string text, Brush fg)
    {
        var p = new StackPanel { Orientation = Orientation.Horizontal };
        p.Children.Add(new TextBlock { Style = (Style)Application.Current.Resources["Icon"], Text = icon, FontSize = 30, Foreground = fg, Margin = new Thickness(0, 0, 14, 0) });
        p.Children.Add(new TextBlock { Text = text, FontSize = 26, FontWeight = FontWeights.SemiBold, Foreground = fg });
        return p;
    }

    string listShown = "";
    void DrawList(List<Track> all, long now)
    {
        string key = string.Join("|", all.Select(t => $"{t.Mac}{(int)t.Rssi}{t.Match.Conf}{(now - t.LastSeen) / 1000}"));
        if (key == listShown) return;
        listShown = key;
        ListEmpty.Visibility = all.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        ListRows.Children.Clear();
        foreach (Track t in all)
        {
            var g = new Grid { Margin = new Thickness(20, 0, 12, 0) };
            foreach (var w in new[] { new GridLength(60), new GridLength(1, GridUnitType.Star), new GridLength(130), new GridLength(110), new GridLength(170) }) g.ColumnDefinitions.Add(new ColumnDefinition { Width = w });
            void Put(int col, UIElement e) { Grid.SetColumn(e, col); g.Children.Add(e); }
            Brush c = !detector.Alerts(t) ? Dim : t.IsCamera ? Lilac : t.Rssi >= detector.CloseRssi ? Red : Amber;
            Put(0, new TextBlock { Style = (Style)FindResource("Icon"), Text = t.IsCamera ? "\uE722" : t.Match.Vendor == Vendor.Router ? "\uE701" : "\uE804", FontSize = 32, Foreground = c });
            var name = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            name.Children.Add(new TextBlock { Text = t.Name(now), FontSize = 27, FontWeight = FontWeights.SemiBold });
            name.Children.Add(new TextBlock { Text = $"{t.Source}, {t.MacText}, {(now - t.LastSeen) / 1000} s ago", FontSize = 17, Foreground = Dim });
            Put(1, name);
            Put(2, new TextBlock { Text = $"{(int)t.Rssi} dBm".Replace('-', '−'), FontSize = 24 });
            Put(3, new TextBlock { Text = $"{detector.Confidence(t.Match)}%", FontSize = 24 });
            var b = new Button { Content = "Ignore", Height = 62, Tag = t.Mac };
            b.Click += (s, _) => Ignore((ulong)((Button)s).Tag);
            Put(4, b);
            ListRows.Children.Add(new Border { Style = (Style)FindResource("Panel"), Height = 86, Margin = new Thickness(0, 0, 0, 10), Child = g });
        }
    }

    void BuildAgencies()
    {
        (string, string)[] rows = [("Wichita PD", "Axon"), ("Topeka PD", "Axon"), ("Overland Park PD", "Axon"), ("Leavenworth PD", "Axon"), ("Bonner Springs PD", "Axon"),
            ("McPherson PD", "Axon"), ("Reno Co. Sheriff", "Axon"), ("Goddard PD", "WatchGuard"), ("Wildlife & Parks", "Digital Ally"), ("KU and K-State", "Digital Ally"), ("Highway Patrol", "Axon")];
        foreach (var (who, what) in rows)
        {
            var d = new DockPanel { Margin = new Thickness(20, 0, 20, 0), LastChildFill = false };
            var right = new TextBlock { Text = what, FontSize = 24, Foreground = Dim };
            DockPanel.SetDock(right, Dock.Right);
            d.Children.Add(new TextBlock { Text = who, FontSize = 24 });
            d.Children.Add(right);
            Agencies.Children.Add(d);
        }
    }

    void BuildTiles()
    {
        Tiles.Children.Clear();
        void Tile(string icon, string name, string value, Action act, bool strong = false)
        {
            var p = new Grid { Margin = new Thickness(18, 10, 14, 10) };
            p.Children.Add(new TextBlock { Style = (Style)FindResource("Icon"), Text = icon, FontSize = 28, Foreground = strong ? Ink : Cyan, HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Top });
            var s = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            s.Children.Add(new TextBlock { Text = name, FontSize = 19, FontWeight = FontWeights.Normal, Foreground = strong ? Ink : Dim });
            s.Children.Add(new TextBlock { Text = value, FontSize = 27, TextTrimming = TextTrimming.CharacterEllipsis });
            p.Children.Add(s);
            var b = new Button { Content = p, Margin = new Thickness(6), Background = strong ? Red : Card, HorizontalContentAlignment = HorizontalAlignment.Stretch, VerticalContentAlignment = VerticalAlignment.Stretch };
            b.Click += (_, _) => { act(); cfg.Save(); if (page == Page.Setup) BuildTiles(); };
            Tiles.Children.Add(b);
        }
        string OnOff(bool v) => v ? "On" : "Off";
        Tile("\uE81D", "Region", cfg.Region == Region.Kansas ? "Kansas" : "All US", () => cfg.Region = cfg.Region == Region.Kansas ? Region.AllUS : Region.Kansas);
        Tile("\uE9E9", "Sensitivity", new[] { "Low", "Normal", "High" }[cfg.Sensitivity], () => cfg.Sensitivity = (cfg.Sensitivity + 1) % 3);
        Tile("\uE7BA", "Close range", new[] { "Near", "Normal", "Far" }[cfg.CloseRange], () => cfg.CloseRange = (cfg.CloseRange + 1) % 3);
        Tile("\uE722", "Flock cameras", OnOff(cfg.FlockAlerts), () => cfg.FlockAlerts = !cfg.FlockAlerts);
        Tile("\uE804", "Router alerts", OnOff(cfg.RouterAlerts), () => cfg.RouterAlerts = !cfg.RouterAlerts);
        bool blocked = radio?.WifiNote.Contains("Location") == true && cfg.UseWifi;
        Tile("\uE701", blocked ? "Wi-Fi: tap to allow Location" : "Wi-Fi scan", cfg.UseWifi ? radio?.WifiNote ?? "Scanning" : "Off", () =>
        {
            if (blocked) { Process.Start(new ProcessStartInfo("ms-settings:privacy-location") { UseShellExecute = true }); return; }
            cfg.UseWifi = !cfg.UseWifi;
            if (radio != null) radio.UseWifi = cfg.UseWifi;
        });
        Tile("\uE702", "Bluetooth", radio?.BluetoothNote ?? "Listening", () => { if (radio?.BluetoothOn == false) Process.Start(new ProcessStartInfo("ms-settings:bluetooth") { UseShellExecute = true }); });
        Tile("\uE703", "Pair with board", OnOff(cfg.Pair), () => cfg.Pair = !cfg.Pair);
        Tile("\uE720", mic?.Blocked == true ? "Siren: tap to allow microphone" : "Siren listening", cfg.UseMic ? mic?.Note ?? "Listening" : "Off", () =>
        {
            if (mic?.Blocked == true) { Process.Start(new ProcessStartInfo("ms-settings:privacy-microphone") { UseShellExecute = true }); return; }
            cfg.UseMic = !cfg.UseMic;
            if (mic != null) mic.Enabled = cfg.UseMic;
        });
        Tile("\uE767", "Sound", new[] { "Off", "Low", "High" }[cfg.Sound], () => { cfg.Sound = (cfg.Sound + 1) % 3; sound?.Beep(cfg.Sound); });
        Tile("\uE790", "Flashing border", new[] { "Off", "Alert color", "Red and blue" }[cfg.Border], () => cfg.Border = (cfg.Border + 1) % 3);
        Tile("\uE708", "Screen", cfg.Night ? "Night" : "Day", () => { cfg.Night = !cfg.Night; ApplyNight(); });
        Tile("\uE8A5", "Log to file", OnOff(cfg.Log), () => cfg.Log = !cfg.Log);
        Tile("\uE74D", "Clear ignored", $"{cfg.Ignored.Count}", () => cfg.Ignored.Clear());
        Tile("\uE768", "Demo", OnOff(demo), () => ToggleDemo());
        Tile("\uE8FD", "Kansas agencies", "View", () => ShowPage(Page.Kansas));
        Tile("\uE7E8", GetType().Assembly.GetName().Version is { } v ? $"PatrolSense {v.Major}.{v.Minor}.{v.Build}" : "PatrolSense", "Exit", Close, true);
    }

    void DrawBattery()
    {
        if (!GetSystemPowerStatus(out var p) || p.Percent > 100) { BatteryBox.Visibility = BatteryText.Visibility = Visibility.Collapsed; return; }
        BatteryBox.Visibility = Visibility.Visible;
        BatteryText.Visibility = portrait ? Visibility.Collapsed : Visibility.Visible;
        BatteryFill.Width = 34 * p.Percent / 100.0;
        BatteryFill.Fill = p.OnMains == 1 ? Green : p.Percent <= 20 ? Red : Ink;
        BatteryBolt.Visibility = p.OnMains == 1 ? Visibility.Visible : Visibility.Collapsed;
        BatteryText.Text = $"{p.Percent}%";
    }

    // ---------------------------------------------------------------- layout and input

    /// <summary>Landscape puts the scope beside the readouts; portrait stacks them.</summary>
    void Arrange(bool tall)
    {
        portrait = tall;
        Stage.Width = tall ? 800 : 1280;
        Stage.Height = tall ? 1290 : 790;
        ColA.Width = tall ? new GridLength(1, GridUnitType.Star) : new GridLength(620);
        ColB.Width = tall ? new GridLength(0) : new GridLength(1, GridUnitType.Star);
        RowA.Height = new GridLength(tall ? 1.15 : 1, GridUnitType.Star);
        RowB.Height = tall ? new GridLength(1, GridUnitType.Star) : new GridLength(0);
        Grid.SetColumn(Side, tall ? 0 : 1);
        Grid.SetRow(Side, tall ? 1 : 0);
        Radar.Margin = tall ? new Thickness(0, 0, 0, 14) : new Thickness(4, 0, 16, 0);
        TabRadar.Width = TabList.Width = TabSetup.Width = tall ? 108 : 138;
        AppName.Visibility = tall ? Visibility.Collapsed : Visibility.Visible;
        Tiles.Columns = tall ? 2 : 4;
        Agencies.Columns = tall ? 1 : 2;
        BannerText.FontSize = tall ? 46 : 50;
    }

    void ShowPage(Page p)
    {
        page = p;
        RadarPage.Visibility = p == Page.Radar ? Visibility.Visible : Visibility.Collapsed;
        ListPage.Visibility = p == Page.List ? Visibility.Visible : Visibility.Collapsed;
        SetupPage.Visibility = p == Page.Setup ? Visibility.Visible : Visibility.Collapsed;
        KansasPage.Visibility = p == Page.Kansas ? Visibility.Visible : Visibility.Collapsed;
        foreach (var (b, on) in new[] { (TabRadar, p == Page.Radar), (TabList, p == Page.List), (TabSetup, p is Page.Setup or Page.Kansas) })
        {
            b.Background = on ? Cyan : Card;
            b.Foreground = on ? Dark : Ink;
        }
        if (p == Page.Setup) BuildTiles();
        listShown = "?";
        slowAt = 0;
        ApplyNight();
    }

    void ApplyNight() => NightShade.Visibility = cfg.Night ? Visibility.Visible : Visibility.Collapsed;
    void ToggleDemo()
    {
        demo = !demo;
        demoStart = Environment.TickCount64;
        detector.Reset();
        demoEar.Reset();
        dismissedUntil = 0;
        if (demo) ShowPage(Page.Radar);
    }

    void Ignore(ulong mac)
    {
        if (demo) return;
        cfg.Ignored.Add(mac);
        cfg.Save();
        slowAt = 0;
    }

    void OnTab(object s, RoutedEventArgs e) => ShowPage((Page)int.Parse((string)((Button)s).Tag));
    /// <summary>Asks for a second tap, so a stray touch while driving can't close the app.</summary>
    void OnExit(object s, RoutedEventArgs e)
    {
        long now = Environment.TickCount64;
        if (now - exitAskedAt < 4000) { Close(); return; }
        exitAskedAt = now;
        slowAt = 0;
    }

    void OnKansasBack(object s, RoutedEventArgs e) => ShowPage(Page.Setup);
    void OnMute(object s, RoutedEventArgs e) { muted = !muted && (status.Shown != null || siren != SirenKind.None); slowAt = 0; }
    void OnIgnore(object s, RoutedEventArgs e)
    {
        if (siren != SirenKind.None) { dismissedUntil = Environment.TickCount64 + 60000; slowAt = 0; }
        else if (status.Shown is Track t) Ignore(t.Mac);
    }

    void OnKey(object s, KeyEventArgs e)
    {
        switch (e.Key)
        {
            case Key.M or Key.Space: OnMute(s, e); break;
            case Key.I: OnIgnore(s, e); break;
            case Key.D1 or Key.F1: ShowPage(Page.Radar); break;
            case Key.D2 or Key.F2: ShowPage(Page.List); break;
            case Key.D3 or Key.F3: ShowPage(Page.Setup); break;
            case Key.D: ToggleDemo(); break;
            case Key.N: cfg.Night = !cfg.Night; cfg.Save(); ApplyNight(); break;
            case Key.F11:
                bool full = WindowStyle == WindowStyle.None;
                WindowState = WindowState.Normal;
                WindowStyle = full ? WindowStyle.SingleBorderWindow : WindowStyle.None;
                ResizeMode = full ? ResizeMode.CanResize : ResizeMode.NoResize;
                if (!full) WindowState = WindowState.Maximized;
                break;
        }
    }

    /// <summary>Runs the real window off-screen and silent, with the demo on, and reports what happened.</summary>
    public static void Smoke(string file)
    {
        var w = new MainWindow(new Settings { Sound = 0, Border = 1 }, true) { WindowState = WindowState.Normal, WindowStartupLocation = WindowStartupLocation.Manual, Left = -9000, Top = 0, Width = 1280, Height = 800, ShowActivated = false, ShowInTaskbar = false };
        var log = new List<string>();
        int frames = 0, flashes = 0;
        string banner = "";
        bool swap = false;
        CompositionTarget.Rendering += (_, _) => { if (Environment.TickCount64 - w.frameAt < 16) frames++; };
        Application.Current.DispatcherUnhandledException += (_, e) => { log.Add("ERROR " + e.Exception); e.Handled = true; };
        w.Show();
        w.ToggleDemo();
        long start = Environment.TickCount64;
        var t = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(20) };
        t.Tick += (_, _) =>
        {
            double s = (Environment.TickCount64 - start) / 1000.0;
            if (w.flashSwap != swap) { swap = w.flashSwap; flashes++; }
            if (w.BannerText.Text != banner) { banner = w.BannerText.Text; log.Add($"{s:0.0} s: {banner}, {w.NameText.Text}, border {w.Flash.Visibility}"); }
            if (s is > 8 and < 8.05) w.ShowPage(Page.List);
            if (s is > 9 and < 9.05) w.ShowPage(Page.Setup);
            if (s is > 10 and < 10.05) w.ShowPage(Page.Radar);
            if (s is > 24 and < 24.05) w.demoStart -= 28000;           // skip ahead to the siren
            if (s < 45) return;
            t.Stop();
            log.Add($"border changes in 45 s: {flashes}, memory {Environment.WorkingSet / 1048576} MB, processor {Process.GetCurrentProcess().TotalProcessorTime.TotalSeconds / s * 100:0}% of one core");
            log.Add($"radios: {w.radio!.BluetoothNote}; {w.radio.WifiNote}; {w.mic!.Note}; heard {Interlocked.Read(ref w.radio.Heard)}");
            File.WriteAllLines(file, log);
            w.Close();
        };
        t.Start();
    }

    // ---------------------------------------------------------------- pictures of each screen, for checking the layout

    public static void SaveScreens(string dir)
    {
        Directory.CreateDirectory(dir);
        void Shot(string name, bool tall, Action<MainWindow, long> prepare)
        {
            var w = new MainWindow(new Settings { Log = true, Ignored = [1, 2] }, false);
            const long now = 100000;
            w.heard = 47;
            w.Arrange(tall);
            prepare(w, now);
            w.status = w.detector.Evaluate(now);
            w.Refresh(now, name is not ("off" or "wifionly"), name != "off", name != "off");
            if (w.status.Shown is Track t) { w.flashSwap = true; w.DrawFlash(Detector.Level(t.Rssi)); }
            else if (w.siren != SirenKind.None) { w.flashSwap = true; w.DrawFlash(90); }
            w.Radar.Time = 100700;
            var root = w.Root;
            w.Content = null;
            var size = tall ? new Size(800, 1280) : new Size(1280, 800);
            root.Measure(size);
            root.Arrange(new Rect(size));
            root.UpdateLayout();
            var bmp = new RenderTargetBitmap((int)(size.Width * 1.5), (int)(size.Height * 1.5), 144, 144, PixelFormats.Pbgra32);
            bmp.Render(root);
            var png = new PngBitmapEncoder();
            png.Frames.Add(BitmapFrame.Create(bmp));
            using var f = File.Create(System.IO.Path.Combine(dir, name + ".png"));
            png.Save(f);
        }
        static void See(MainWindow w, ulong mac, int from, int to, int n, long now)
        {
            for (int i = 0; i < n; i++) w.detector.Observe(mac, Signatures.Mac(mac), n == 1 ? to : from + (to - from) * i / (n - 1), "Bluetooth", now - (n - i) * 100);
        }
        Shot("clear", false, (_, _) => { });
        Shot("off", false, (_, _) => { });
        Shot("wifionly", false, (_, _) => { });
        Shot("flock", false, (w, n) => See(w, 0xB41E52010203, -70, -66, 6, n));
        Shot("detected", false, (w, n) => { See(w, 0x0025DF010203, -88, -74, 12, n); See(w, 0x003044010203, -80, -80, 3, n); });
        Action<MainWindow, long> close = (w, n) => { See(w, 0x0025DF010203, -80, -46, 20, n); See(w, 0xB41E52010203, -70, -66, 6, n); See(w, 0x003044010203, -80, -80, 3, n); See(w, 0x001D96010203, -75, -72, 6, n); };
        Shot("close", false, close);
        Shot("siren", false, (w, _) => { w.siren = SirenKind.Wail; w.sirenLevel = 64; w.sirenTrend = Trend.Closing; });
        Shot("signal", false, (w, n) => { See(w, 0x0025DF010203, -88, -74, 12, n); w.detector.Observe(0x0025DF010203, Signatures.Mac(0x0025DF010203) with { Signal = true }, -74, "Bluetooth", n); });
        Shot("portrait-siren", true, (w, _) => { w.siren = SirenKind.Yelp; w.sirenLevel = 80; });
        Shot("exit", true, (w, n) => { w.demo = true; w.exitAskedAt = n; });
        Shot("list", false, (w, n) => { close(w, n); w.ShowPage(Page.List); });
        Shot("setup", false, (w, _) => w.ShowPage(Page.Setup));
        Shot("kansas", false, (w, _) => w.ShowPage(Page.Kansas));
        Shot("portrait", true, close);
        Shot("portrait-setup", true, (w, _) => w.ShowPage(Page.Setup));
    }

    [StructLayout(LayoutKind.Sequential)]
    struct PowerStatus { public byte OnMains, Flag, Percent, Saver; public int Life, FullLife; }
    [DllImport("kernel32.dll")] static extern bool GetSystemPowerStatus(out PowerStatus s);
    [DllImport("kernel32.dll")] static extern uint SetThreadExecutionState(uint flags);
}
