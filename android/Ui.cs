// Draws every screen onto a small set of shapes, so the same code can be previewed on a PC.
namespace PatrolSense;

public enum Align { Left, Center, Right }

public interface IDraw
{
    void Box(float x, float y, float w, float h, float radius, uint color);
    void Frame(float x, float y, float w, float h, float thickness, uint color);
    void Disc(float x, float y, float r, uint color);
    void Ring(float x, float y, float r, float thickness, uint color);
    void Line(float x1, float y1, float x2, float y2, float thickness, uint color);
    /// <summary>A slice of a circle. Angles are degrees clockwise from the top.</summary>
    void Slice(float x, float y, float r, float from, float sweep, uint color);
    /// <summary>y is the vertical middle of the text.</summary>
    void Text(string s, float x, float y, float size, uint color, Align align = Align.Left, bool bold = false);
    float Width(string s, float size, bool bold = false);
}

public sealed class Ui(Core core)
{
    public const string Version = "1.3.0";
    public enum Page { Radar, List, Setup, Kansas }
    public Page Current = Page.Radar;

    const uint Bg = 0xFF071426, Card = 0xFF0F2540, CardUp = 0xFF19385C, Ink = 0xFFF2F7FC, Dim = 0xFFA3BCD2, Off = 0xFF1B3A5C, Grid = 0xFF25577C, Cyan = 0xFF5AD2EB,
        Green = 0xFF12814A, Violet = 0xFF7434CC, Lilac = 0xFFC486FF, Amber = 0xFFFFB01A, Red = 0xFFD9182A, Blue = 0xFF1E5BFF, Grey = 0xFF4A5B6E;

    readonly List<(float X, float Y, float W, float H, Action Do)> spots = [];
    IDraw g = null!;
    long now, exitAskedAt = long.MinValue / 2;
    float W, H;
    /// <summary>Pixels per layout unit. The short side of the screen is always 400 units.</summary>
    public static float Scale(float w, float h) => Math.Min(w, h) / 400;

    static uint Fade(uint c, float a) => c & 0xFFFFFF | (uint)(Math.Clamp(a, 0, 1) * 255) << 24;
    static string Minus(int v) => $"{v}".Replace('-', '−');

    public void Tap(float x, float y, long at)
    {
        now = at;
        for (int i = spots.Count - 1; i >= 0; i--)
        {
            var s = spots[i];
            if (x < s.X || y < s.Y || x > s.X + s.W || y > s.Y + s.H) continue;
            s.Do();
            return;
        }
    }

    void Spot(float x, float y, float w, float h, Action act) => spots.Add((x, y, w, h, act));

    void Button(float x, float y, float w, float h, string s, uint back, uint ink, float size, Action? act)
    {
        g.Box(x, y, w, h, 10, back);
        g.Text(s, x + w / 2, y + h / 2, size, ink, Align.Center, true);
        if (act != null) Spot(x, y, w, h, act);
    }

    string Fit(string s, float room, float size, bool bold = false)
    {
        if (g.Width(s, size, bold) <= room) return s;
        while (s.Length > 1 && g.Width(s + "…", size, bold) > room) s = s[..^1];
        return s.TrimEnd() + "…";
    }

    uint StateColor() => core.Siren != SirenKind.None ? Red : core.Status.State switch
    {
        State.Close => Red,
        State.Detected => Amber,
        _ => core.Status.Camera != null ? Violet : Green,
    };

    /// <summary>Everything is in layout units. The insets keep clear of camera holes and rounded corners.</summary>
    public void Draw(IDraw draw, float width, float height, float left, float top, float right, float bottom, long time)
    {
        (g, W, H, now) = (draw, width, height, time);
        spots.Clear();
        g.Box(0, 0, W, H, 0, Bg);
        const float pad = 14;
        float x = left + pad, w = W - left - right - 2 * pad, y = top + pad, end = H - bottom - pad;
        bool wide = W > H;
        y = Header(x, y, w, wide);
        y = Banner(x, y, w, wide ? 48 : 64);
        switch (Current)
        {
            case Page.Radar: Radar(x, y, w, end - y, wide); break;
            case Page.List: List(x, y, w, end - y); break;
            case Page.Setup: Setup(x, y, w, end - y, wide ? 4 : 2); break;
            default: Kansas(x, y, w, end - y, wide); break;
        }
        if (core.Cfg.Night) g.Box(0, 0, W, H, 0, 0x8C000000);
        Flash();
    }

    void Flash()
    {
        if (!core.Alerting || core.Cfg.Border == 0) return;
        float strength = core.Level / 100f;
        bool redBlue = core.Cfg.Border == 2 && (core.Status.State != State.Clear || core.Siren != SirenKind.None);
        g.Frame(0, 0, W, H, 9, redBlue ? Fade(core.FlashOn ? Red : Blue, 0.55f + 0.45f * strength) : Fade(StateColor(), core.FlashOn ? 0.6f + 0.4f * strength : 0.08f));
    }

    float Header(float x, float y, float w, bool wide)
    {
        const float h = 38;
        float mid = y + h / 2, r = x + w;
        bool asking = now - exitAskedAt < 4000;
        Button(r - 58, y, 58, h, asking ? "Sure?" : "Exit", asking ? Red : Card, Ink, 15, () =>
        {
            if (now - exitAskedAt < 4000) core.Host.Exit(); else exitAskedAt = now;
        });
        r -= 68;
        void Right(string s, uint c, float size, bool bold = false) { g.Text(s, r, mid, size, c, Align.Right, bold); r -= g.Width(s, size, bold) + 9; }
        Right(DateTime.Now.ToString("h:mm"), Ink, 16, true);
        var (percent, charging) = core.Host.Battery;
        if (percent >= 0) Right($"{percent}%", charging ? 0xFF3CC86E : percent <= 20 ? 0xFFFF5A64 : Ink, 13);
        Right("Wi-Fi", core.Host.WifiOn ? Cyan : core.Cfg.UseWifi ? Amber : Grey, 13);
        Right("BT", core.Host.BluetoothOn ? Cyan : 0xFFFF5A64, 13);
        Right("Mic", core.Host.MicOn ? Cyan : core.Cfg.UseMic ? Amber : Grey, 13);
        if (core.Cfg.Pair) Right("Pair", core.Paired ? Cyan : Amber, 13);   // cyan once the board is in range
        string name = core.Demo ? "DEMO" : "PatrolSense";
        g.Text(name, x, mid, 18, core.Demo ? Amber : Ink, Align.Left, true);

        float tx = x, ty = y + h + 8, tw = w, th = 42;
        if (wide) { tx = x + g.Width("PatrolSense", 18, true) + 16; ty = y; tw = r - tx - 6; th = h; }
        string[] names = ["Radar", "List", "Setup"];
        for (int i = 0; i < 3; i++)
        {
            var page = (Page)i;
            bool on = Current == page || Current == Page.Kansas && page == Page.Setup;
            Button(tx + i * (tw + 6) / 3, ty, (tw + 6) / 3 - 6, th, names[i], on ? Cyan : Card, on ? Bg : Ink, 16, () => Current = page);
        }
        return ty + th + 8;
    }

    float Banner(float x, float y, float w, float h)
    {
        string title = core.Title;
        if (title == "") return y;                           // clear and listening: no banner shown
        bool idle = !core.Alerting;
        uint ink = core.Siren == SirenKind.None && core.Status.State == State.Detected ? Bg : Ink;
        string note = core.Siren != SirenKind.None ? "Check your mirrors" : core.Status.Signal ? "Lights may be on" : idle ? core.Host.BluetoothNote : "";
        g.Box(x, y, w, h, 12, idle ? Grey : StateColor());
        g.Text(Fit(title, w - 20, h * 0.42f, true), x + w / 2, note == "" ? y + h / 2 : y + h * 0.38f, h * 0.42f, ink, Align.Center, true);
        if (note != "") g.Text(Fit(note, w - 20, 12.5f), x + w / 2, y + h * 0.8f, 12.5f, ink, Align.Center);
        return y + h + 8;
    }

    void Radar(float x, float y, float w, float h, bool wide)
    {
        const float gap = 8;
        float[] rows = wide ? [54, 84, 60, 50] : [58, 92, 68, 58];
        float below = rows.Sum() + 3 * gap;
        float side = wide ? Math.Min(h, w * 0.45f) : Math.Min(w, h - below - gap);
        Scope(wide ? x + side / 2 : x + w / 2, y + (wide ? h : side) / 2, side / 2 - 4);
        if (wide) { x += side + 14; w -= side + 14; }
        else y += h - below;

        Track? t = core.Status.Shown;
        bool siren = core.Siren != SirenKind.None;
        Trend trend = siren ? core.SirenTrend : t?.Trend ?? Trend.Unknown;
        string trendText = trend switch { Trend.Closing => siren ? "Louder" : "Closing", Trend.Leaving => siren ? "Fading" : "Leaving", Trend.Steady => "Steady", _ => "–" };
        (string, string, uint)[] stats = [("Trend", trendText, trend == Trend.Closing ? Amber : Ink), ("Signal, dBm", t == null ? "–" : Minus((int)t.Rssi), Ink),
            ("Tracked", $"{core.Detector.List(now).Count}", Ink), ("Heard/s", $"{core.Heard}", Ink)];
        float sw = (w + gap) / 4;
        for (int i = 0; i < 4; i++)
        {
            g.Box(x + i * sw, y, sw - gap, rows[0], 10, Card);
            g.Text(stats[i].Item1, x + i * sw + 9, y + rows[0] * 0.28f, 12, Dim);
            g.Text(stats[i].Item2, x + i * sw + 9, y + rows[0] * 0.67f, i == 0 ? 17 : 21, stats[i].Item3, Align.Left, true);
        }
        y += rows[0] + gap;

        int conf = t == null ? 0 : core.Detector.Confidence(t.Match);
        string name = siren ? core.Siren == SirenKind.Yelp ? "Siren, fast yelp" : "Siren, slow wail" : t != null ? t.Name(now)
            : core.Status.Possible != Vendor.None ? $"Possible: {Signatures.Name(core.Status.Possible)}" : "Nothing detected";
        string detail = siren ? t == null ? "Heard by the microphone. No direction." : $"Microphone. Also nearby: {t.Name(now)}"
            : t == null ? "Listening for police and Flock equipment" : core.Status.Signal ? $"{t.Source}. A light bar or other trigger went off."
            : core.Status.Best != null && core.Status.Camera != null ? $"{t.Source}. Also nearby: {Signatures.Name(core.Status.Camera.Match.Vendor)}" : t.Source;
        g.Box(x, y, w, rows[1], 10, Card);
        string match = siren || t == null ? "" : $"{conf}% match";
        g.Text(Fit(name, w - 34 - g.Width(match, 15, true), 21, true), x + 12, y + rows[1] * 0.27f, 21, siren || t != null ? Ink : Dim, Align.Left, true);
        g.Text(match, x + w - 12, y + rows[1] * 0.27f, 15, Ink, Align.Right, true);
        g.Text(Fit(detail, w - 24, 12.5f), x + 12, y + rows[1] * 0.55f, 12.5f, Dim);
        double fill = (siren ? core.SirenLevel : conf) * 24 / 100.0;
        float cw = (w - 24 + 3) / 24;
        for (int i = 0; i < 24; i++) g.Box(x + 12 + i * cw, y + rows[1] * 0.74f, cw - 3, 11, 2, i < Math.Round(fill) ? StateColor() : Off);
        y += rows[1] + gap;

        g.Box(x, y, w, rows[2], 10, Card);
        float ax = x + 16, aw = w - 40, ay = y + rows[2] * 0.52f;
        float At(double ft) => ax + aw * (float)(Math.Log10(ft / 5) / Math.Log10(200));
        g.Box(ax, ay, aw, 7, 3.5f, Off);
        if (t != null)
        {
            var (near, far) = Detector.DistanceBand(t.Rssi);
            g.Box(At(near), ay, Math.Max(7, At(far) - At(near)), 7, 3.5f, StateColor());
            g.Text($"Rough distance: {near} to {far} ft", x + 12, y + rows[2] * 0.25f, 12.5f, Dim);
        }
        else g.Text(siren ? "No distance for sound alone" : "Rough distance", x + 12, y + rows[2] * 0.25f, 12.5f, Dim);
        foreach (int ft in new[] { 5, 30, 100, 300, 1000 }) g.Text(ft == 1000 ? "1000 ft" : $"{ft}", At(ft) + (ft == 1000 ? 12 : 0), y + rows[2] * 0.83f, 11, Dim, ft == 1000 ? Align.Right : Align.Center);
        y += rows[2] + gap;

        bool silent = core.Cfg.Sound == 0, any = core.Alerting;
        Button(x, y, (w - gap) / 2, rows[3], silent ? "Sound off" : core.Muted ? "Muted" : "Mute", core.Muted ? Amber : CardUp, core.Muted ? Bg : any ? Ink : Dim, 17, core.ToggleMute);
        Button(x + (w + gap) / 2, y, (w - gap) / 2, rows[3], siren ? "Dismiss 1 min" : "Ignore this", CardUp, any ? Ink : Dim, 17, () => core.Ignore(now));
    }

    void Scope(float cx, float cy, float r)
    {
        g.Disc(cx, cy, r, 0xFF0A2440);
        bool live = core.Demo || core.Host.BluetoothOn;
        float sweep = now % 3000 * 360 / 3000f;
        if (live) for (int i = 0; i < 20; i++) g.Slice(cx, cy, r, sweep - 66 + i * 3.3f, 66 - i * 3.3f, Fade(Cyan, 0.035f));
        for (int i = 1; i < 4; i++) g.Ring(cx, cy, r * i / 4, 1, Grid);
        g.Line(cx - r, cy, cx + r, cy, 1, Grid);
        g.Line(cx, cy - r, cx, cy + r, 1, Grid);
        g.Ring(cx, cy, r, 2, Cyan);
        if (live) { double a = sweep * Math.PI / 180; g.Line(cx, cy, cx + r * (float)Math.Sin(a), cy - r * (float)Math.Cos(a), 2, Cyan); }
        foreach (Track t in core.Detector.List(now).OrderBy(core.Detector.Alerts))
        {
            bool alert = core.Detector.Alerts(t), close = !t.IsCamera && t.Rssi >= core.Detector.CloseRssi;
            double a = t.Angle * Math.PI / 180, d = r * (0.14 + 0.78 * (100 - Detector.Level(t.Rssi)) / 100);
            float px = cx + (float)(d * Math.Sin(a)), py = cy - (float)(d * Math.Cos(a));
            float glow = (sweep - t.Angle + 360) % 360 < 200 ? 1 : 0.6f;             // brightens as the sweep passes
            uint c = !alert ? 0xFFAAB2BE : t.Match.Vendor == Vendor.Drone ? Blue : t.IsCamera ? Lilac : close ? 0xFFFF3C42 : Amber;
            if (!alert) { g.Disc(px, py, 4, Fade(c, 0.7f * glow)); continue; }
            g.Disc(px, py, 17, Fade(c, 0.12f * glow));
            g.Disc(px, py, 12, Fade(c, 0.18f * glow));
            if (t.IsCamera) g.Box(px - 7, py - 7, 14, 14, 2, Fade(c, glow)); else g.Disc(px, py, 8, Fade(c, glow));
            if (close) g.Ring(px, py, 14, 1.5f, Fade(c, glow));
        }
        g.Disc(cx, cy, 4, Ink);
    }

    void List(float x, float y, float w, float h)
    {
        List<Track> all = core.Detector.List(now);
        if (all.Count == 0) g.Text("Nothing detected", x + w / 2, y + h / 2, 18, Dim, Align.Center);
        const float row = 58;
        for (int i = 0; i < all.Count && (i + 1) * (row + 7) - 7 <= h; i++, y += row + 7)
        {
            Track t = all[i];
            uint c = !core.Detector.Alerts(t) ? Dim : t.Match.Vendor == Vendor.Drone ? Blue : t.IsCamera ? Lilac : t.Rssi >= core.Detector.CloseRssi ? 0xFFFF5A64 : Amber;
            g.Box(x, y, w, row, 10, Card);
            g.Box(x, y + 10, 5, row - 20, 2.5f, c);
            float room = w - 16 - 172;
            g.Text(Fit(t.Name(now), room, 17, true), x + 16, y + 21, 17, Ink, Align.Left, true);
            g.Text(Fit($"{t.Source}, {(now - t.LastSeen) / 1000} s ago", room, 12), x + 16, y + 41, 12, Dim);
            g.Text($"{Minus((int)t.Rssi)} dBm", x + w - 92, y + 21, 15, Ink, Align.Right, true);
            g.Text($"{core.Detector.Confidence(t.Match)}% match", x + w - 92, y + 41, 12, Dim, Align.Right);
            Button(x + w - 82, y + 9, 74, row - 18, "Ignore", CardUp, Ink, 14, () => core.Ignore(t.Mac));
        }
    }

    void Setup(float x, float y, float w, float h, int columns)
    {
        Settings c = core.Cfg;
        IHost host = core.Host;
        static string OnOff(bool v) => v ? "On" : "Off";
        (string Name, string Value, Action Do)[] tiles =
        [
            ("Region", c.Region == Region.Kansas ? "Kansas" : "All US", () => c.Region = c.Region == Region.Kansas ? Region.AllUS : Region.Kansas),
            ("Sensitivity", new[] { "Low", "Normal", "High" }[c.Sensitivity], () => c.Sensitivity = (c.Sensitivity + 1) % 3),
            ("Close range", new[] { "Near", "Normal", "Far" }[c.CloseRange], () => c.CloseRange = (c.CloseRange + 1) % 3),
            ("Flock cameras", OnOff(c.FlockAlerts), () => c.FlockAlerts = !c.FlockAlerts),
            ("Router alerts", OnOff(c.RouterAlerts), () => c.RouterAlerts = !c.RouterAlerts),
            ("Pair with board", OnOff(c.Pair), () => c.Pair = !c.Pair),
            ("Run in background", OnOff(c.Background), () => c.Background = !c.Background),
            ("Bluetooth", host.BluetoothNote, () => host.Fix("bluetooth")),
            ("Wi-Fi scan", c.UseWifi ? host.WifiNote : "Off", () => { if (!c.UseWifi || !host.Fix("wifi")) c.UseWifi = !c.UseWifi; }),
            ("Siren listening", c.UseMic ? host.MicNote : "Off", () => { if (!c.UseMic || !host.Fix("mic")) c.UseMic = !c.UseMic; }),
            ("RTL-SDR", host.RtlSdrNote, () => host.CheckRtlSdr()),
            ("Sound", new[] { "Off", "Low", "High" }[c.Sound], () => { c.Sound = (c.Sound + 1) % 3; host.Play(Tone.Beep, c.Sound); }),
            ("Flashing border", new[] { "Off", "Alert color", "Red and blue" }[c.Border], () => c.Border = (c.Border + 1) % 3),
            ("Screen", c.Night ? "Night" : "Day", () => c.Night = !c.Night),
            ("Clear ignored", $"{c.Ignored.Count}", c.Ignored.Clear),
            ("Log to file", OnOff(c.Log), () => c.Log = !c.Log),
            ("Share log", "Send", host.ShareLog),
            ("Demo", OnOff(core.Demo), () => { core.ToggleDemo(now); if (core.Demo) Current = Page.Radar; }),
            ("Kansas agencies", "View", () => Current = Page.Kansas),
            ("Version", $"v{core.Host.Version}", () => { }),
        ];
        const float gap = 7;
        int rowCount = (tiles.Length + columns - 1) / columns;   // round up so the last row isn't drawn off-screen
        float tw = (w + gap) / columns, th = Math.Min(84, (h + gap) / rowCount);
        for (int i = 0; i < tiles.Length; i++)
        {
            float tx = x + i % columns * tw, ty = y + i / columns * th;
            var t = tiles[i];
            g.Box(tx, ty, tw - gap, th - gap, 10, Card);
            g.Text(t.Name, tx + 12, ty + (th - gap) * 0.32f, 12.5f, Dim);
            g.Text(Fit(t.Value, tw - gap - 20, 17, true), tx + 12, ty + (th - gap) * 0.68f, 17, Ink, Align.Left, true);
            Spot(tx, ty, tw - gap, th - gap, () => { t.Do(); host.Save(); });
        }
    }

    static readonly (string, string)[] Agencies = [("Wichita PD", "Axon"), ("Topeka PD", "Axon"), ("Overland Park PD", "Axon"), ("Leavenworth PD", "Axon"), ("Bonner Springs PD", "Axon"),
        ("McPherson PD", "Axon"), ("Reno Co. Sheriff", "Axon"), ("Highway Patrol", "Axon"), ("Goddard PD", "WatchGuard"), ("Wildlife & Parks", "Digital Ally"), ("KU and K-State", "Digital Ally")];

    void Kansas(float x, float y, float w, float h, bool wide)
    {
        g.Box(x, y, w, h, 12, Card);
        int columns = wide ? 2 : 1, rows = (Agencies.Length + columns - 1) / columns;
        float cw = (w - 28 + 24) / columns, rh = Math.Min(34, (h - 70) / rows);
        for (int i = 0; i < Agencies.Length; i++)
        {
            float rx = x + 14 + i % columns * cw, ry = y + 12 + (i / columns + 0.5f) * rh;
            g.Text(Agencies[i].Item1, rx, ry, 15, Ink);
            g.Text(Agencies[i].Item2, rx + cw - 24, ry, 15, Dim, Align.Right);
        }
        Button(x + w - 94, y + h - 52, 82, 42, "Back", CardUp, Ink, 15, () => Current = Page.Setup);
        g.Text("Public and local reports. May be old.", x + 14, y + h - 40, 12, Dim);
        g.Text($"PatrolSense {Version} for Android", x + 14, y + h - 22, 12, Dim);
    }
}
