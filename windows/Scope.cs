using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace PatrolSense;

/// <summary>The radar scope. Everything is vector-drawn, so it stays sharp at any scaling.</summary>
public sealed class Scope : FrameworkElement
{
    public IReadOnlyList<(Track Track, bool Alerts, bool Close)> Items = [];
    public bool Live = true;
    public double Time;                                 // milliseconds

    static Brush B(byte a, byte r, byte g, byte b) { var x = new SolidColorBrush(Color.FromArgb(a, r, g, b)); x.Freeze(); return x; }
    static Pen P(Brush b, double w, DashStyle? d = null) { var x = new Pen(b, w) { DashStyle = d ?? DashStyles.Solid, StartLineCap = PenLineCap.Round, EndLineCap = PenLineCap.Round }; x.Freeze(); return x; }
    static readonly Brush Face = MakeFace();
    static readonly Pen Ring = P(B(150, 62, 142, 184), 1.4), Fine = P(B(70, 62, 142, 184), 1), Rim = P(B(255, 90, 210, 235), 2.5), Hand = P(B(255, 170, 240, 255), 2.5);
    static readonly Pen Tick = P(B(170, 90, 210, 235), 1.6);
    // Nested slices that share the leading edge. Their faint layers add up to a smooth fade.
    const int Layers = 36;
    static readonly Brush Slice = B(7, 70, 215, 240);

    static Brush MakeFace()
    {
        var g = new RadialGradientBrush(Color.FromRgb(12, 52, 84), Color.FromRgb(4, 18, 36)) { RadiusX = 0.6, RadiusY = 0.6 };
        g.Freeze();
        return g;
    }

    static Color ColorOf(Track t, bool alerts, bool close) =>
        !alerts ? Color.FromRgb(150, 170, 190) : t.IsCamera ? Color.FromRgb(196, 134, 255)
        : t.Match.Vendor == Vendor.Drone ? Color.FromRgb(64, 160, 255) : close ? Color.FromRgb(255, 70, 80) : Color.FromRgb(255, 184, 28);

    // High-res blip artwork, embedded in the exe. Same mapping as the ESP32-DIV: camera, car (Axon
    // Signal / emergency vehicle), drone, else officer.
    static ImageSource Icon(string name)
    {
        var bi = new BitmapImage();
        bi.BeginInit();
        bi.UriSource = new Uri($"pack://application:,,,/icons/{name}.png");
        bi.CacheOption = BitmapCacheOption.OnLoad;
        bi.EndInit();
        bi.Freeze();
        return bi;
    }
    static readonly ImageSource IcoOfficer = Icon("officer"), IcoCar = Icon("police_car"), IcoCamera = Icon("camera"), IcoDrone = Icon("drone");
    static ImageSource IconFor(Track t, long now) =>
        t.IsCamera ? IcoCamera : t.Match.Vendor == Vendor.Drone ? IcoDrone : t.SignalActive(now) ? IcoCar : IcoOfficer;

    protected override void OnRender(DrawingContext dc)
    {
        double size = Math.Min(ActualWidth, ActualHeight), r = size / 2 - 6;
        if (r <= 0) return;
        var c = new Point(ActualWidth / 2, ActualHeight / 2);
        Point At(double deg, double d) => new(c.X + Math.Sin(deg * Math.PI / 180) * d, c.Y - Math.Cos(deg * Math.PI / 180) * d);

        dc.DrawEllipse(Face, null, c, r, r);
        double sweep = Time % 3000 / 3000 * 360;
        if (Live)
            for (int i = 1; i <= Layers; i++)
            {
                double width = 80 * Math.Pow(i / (double)Layers, 1.6);
                var g = new StreamGeometry();
                using (var x = g.Open())
                {
                    x.BeginFigure(c, true, true);
                    x.LineTo(At(sweep - width, r), false, false);
                    x.ArcTo(At(sweep, r), new Size(r, r), 0, false, SweepDirection.Clockwise, false, false);
                }
                g.Freeze();
                dc.DrawGeometry(Slice, null, g);
            }
        for (int i = 1; i <= 3; i++) dc.DrawEllipse(null, Ring, c, r * i / 4, r * i / 4);
        dc.DrawLine(Fine, At(0, r), At(180, r));
        dc.DrawLine(Fine, At(90, r), At(270, r));
        for (int d = 0; d < 360; d += 10) dc.DrawLine(Tick, At(d, r), At(d, r - (d % 30 == 0 ? 14 : 7)));
        dc.DrawEllipse(null, Rim, c, r, r);
        if (Live) dc.DrawLine(Hand, c, At(sweep, r));

        foreach (var (t, alerts, close) in Items.OrderBy(i => i.Alerts))
        {
            Point p = At(t.Angle, r * (0.1 + (100 - Detector.Level(t.Rssi)) / 100.0 * 0.8));
            double behind = (sweep - t.Angle + 360) % 360;               // brightest just after the sweep passes
            double glow = 0.45 + 0.55 * (1 - behind / 360);
            Color k = ColorOf(t, alerts, close);
            double s = alerts ? 13 : 7;
            var halo = new RadialGradientBrush(Color.FromArgb((byte)(150 * glow), k.R, k.G, k.B), Color.FromArgb(0, k.R, k.G, k.B));
            if (alerts) dc.DrawEllipse(halo, null, p, s * 3.2, s * 3.2);
            if (alerts)
            {
                double h = s * 1.3;                       // the halo (tinted by proximity) sits behind the icon
                dc.PushOpacity(glow);
                dc.DrawImage(IconFor(t, (long)Time), new Rect(p.X - h, p.Y - h, 2 * h, 2 * h));
                dc.Pop();
            }
            else dc.DrawEllipse(new SolidColorBrush(Color.FromArgb((byte)(255 * glow), k.R, k.G, k.B)), null, p, s, s);
            if (close && alerts)
            {
                double pulse = Time % 900 / 900;
                dc.DrawEllipse(null, new Pen(new SolidColorBrush(Color.FromArgb((byte)(220 * (1 - pulse)), k.R, k.G, k.B)), 3), p, s + 26 * pulse, s + 26 * pulse);
            }
        }
        dc.DrawEllipse(Brushes.White, null, c, 6, 6);
    }
}

/// <summary>Rough distance, as a band on a log scale from 5 to 1000 feet.</summary>
public sealed class DistanceBar : FrameworkElement
{
    public (int Near, int Far)? Band;
    public Brush Fill = Brushes.Orange;
    static readonly Typeface Face = new("Segoe UI Variable Text, Segoe UI");

    protected override void OnRender(DrawingContext dc)
    {
        double w = ActualWidth - 24;
        double X(double ft) => 12 + w * Math.Log10(ft / 5) / Math.Log10(200);
        var track = new SolidColorBrush(Color.FromRgb(24, 52, 82));
        var label = new SolidColorBrush(Color.FromRgb(160, 186, 208));
        dc.DrawRoundedRectangle(track, null, new Rect(12, 4, w, 16), 8, 8);
        if (Band is var (near, far)) dc.DrawRoundedRectangle(Fill, null, new Rect(X(near), 4, Math.Max(16, X(far) - X(near)), 16), 8, 8);
        foreach (int ft in new[] { 5, 30, 100, 300, 1000 })
        {
            dc.DrawLine(new Pen(label, 1.5), new Point(X(ft), 25), new Point(X(ft), 31));
            var t = new FormattedText(ft == 1000 ? "1000 ft" : $"{ft}", System.Globalization.CultureInfo.InvariantCulture, FlowDirection.LeftToRight, Face, 16, label, VisualTreeHelper.GetDpi(this).PixelsPerDip);
            dc.DrawText(t, new Point(Math.Clamp(X(ft) - t.Width / 2, 2, ActualWidth - t.Width - 2), 33));
        }
    }
}
