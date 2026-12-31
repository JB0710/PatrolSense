// Checks for the detection logic, mirroring test/test_detector.cpp, plus a live radio check.
using System.IO;
using System.Text;

namespace PatrolSense;

static class Checks
{
    public static int Run(string file)
    {
        int n = 0;
        var bad = new List<string>();
        void Check(bool ok, [System.Runtime.CompilerServices.CallerArgumentExpression(nameof(ok))] string what = "") { n++; if (!ok) bad.Add(what); }
        const ulong ax = 0x0025DF010203, rnd = 0x5A0102030405, rt = 0x003044090909, fl = 0xB41E52010203, zep = 0x48468D010101, pv = 0x9C83BF010101;
        static (byte, byte[]) S(byte t, params byte[] d) => (t, d);
        static (byte, byte[]) N(string s) => (9, Encoding.ASCII.GetBytes(s));
        Match Ble(params (byte, byte[])[] s) => Signatures.Ble(rnd, s);

        Check(Signatures.Mac(ax).Vendor == Vendor.Axon); Check(!Signatures.Mac(rnd).Found);
        Check(Signatures.Mac(0x0050C26DC123).Vendor == Vendor.MobileVision); Check(!Signatures.Mac(0x0050C26DD123).Found); Check(!Signatures.Mac(0x111111A4B123).Found);
        Check(Ble(S(0xFF, 0x4D, 3, 1, 2)).Conf == 60); Check(Ble(S(0xFF, 0x4D, 3, 1, 2), S(3, 0x81, 0xFC)).Conf == 80);
        Check(!Ble(S(0xFF, 0x4C, 0, 1, 2)).Found); Check(!Ble(S(0x16, 0x0F, 0x18, 0x81, 0xFC)).Found); Check(!Ble(S(0xFF, 0x4D)).Found); Check(!Ble(S(3, 0x81)).Found);
        Check(Ble(S(0xFF, [1, 2, .. "BWCDEVICE"u8])).Conf == 90);
        // Drone Remote ID: service data UUID 0xFFFA + ODID app code 0x0D
        Check(Ble(S(0x16, 0xFA, 0xFF, 0x0D, 0x00)) is { Vendor: Vendor.Drone, Conf: 90 });
        Check(!Ble(S(0x16, 0xF9, 0xFF, 0x0D, 0x00)).Found); Check(!Ble(S(0x16, 0xFA, 0xFF, 0x0C, 0x00)).Found);
        Check(Signatures.Ssid("AB3-X60A").Conf == 80); Check(!Signatures.Ssid("AB5-X").Found); Check(!Signatures.Ssid("ABC").Found); Check(Signatures.Ssid("AXON-1").Found); Check(!Signatures.Ssid("Axon12-5g").Found);
        Check(Signatures.Ssid("Flock-A1").Conf == 88); Check(!Signatures.Ssid("Flocking").Found);
        Check(Ble(N("FS Ext Battery")).Conf == 80); Check(Ble(N("Penguin-0123456789")).Conf == 70); Check(Ble(N("Penguin-0123456789"), S(0xFF, 0xC8, 9)).Conf == 80);
        Check(Ble(N("FS-9A3F10")).Conf == 70); Check(!Ble(N("FS-Speaker")).Found); Check(!Ble(N("Penguin-Lamp")).Found); Check(Ble(N("Lamp"), S(0xFF, 0xC8, 9)).Conf == 40); Check(Ble(N("Flock X")).Conf == 55);
        Check(Ble(S(7, 0xFB, 0x34, 0x9B, 0x5F, 0x80, 0, 0, 0x80, 0, 0x10, 0, 0, 0, 0x31, 0, 0)).Vendor == Vendor.FlockAudio);
        // --- RFSentinel / Argus DB signature additions ---
        Check(Ble(S(0xFF, 0x53, 0x0D)) is { Vendor: Vendor.Glasses, Conf: 70 });                 // Ray-Ban/Luxottica company ID
        Check(Ble(S(0xFF, 0xC2, 0x03)).Vendor == Vendor.Glasses); Check(Ble(S(0xFF, 0x0C, 0x06)).Vendor == Vendor.Glasses);
        Check(Ble(S(0x03, 0x45, 0xFE)).Vendor == Vendor.Glasses);                                 // smart-glasses service UUID 0xFE45
        Check(Ble(S(0xFF, 0xEC, 0x04)) is { Vendor: Vendor.Motorola, Conf: 75 });                 // Motorola Solutions company ID (radio: alerts strongly)
        Check(Ble(S(0x03, 0x8E, 0xFD)).Vendor == Vendor.Motorola); Check(Ble(S(0x03, 0x04, 0xFE)).Vendor == Vendor.Motorola);
        Check(Ble(S(0x06, 0x8F, 0x95, 0xC0, 0x2A, 0x87, 0x0A, 0xF7, 0x95, 0x52, 0x46, 0x94, 0x83, 0x58, 0xAE, 0x20, 0x23)).Vendor == Vendor.Motorola); // PTT 128-bit
        Check(Ble(S(0x06, 0x6F, 0x2E, 0x17, 0xDF, 0x14, 0x18, 0xE5, 0x9F, 0xA8, 0x46, 0x32, 0x95, 0x38, 0xBB, 0xCC, 0xE8)) is { Vendor: Vendor.Flock, Conf: 80 }); // Flock battery UUID
        Check(Ble(S(0x06, 0xF6, 0x6F, 0xA2, 0xE9, 0x7E, 0x96, 0x38, 0xA6, 0xD7, 0x42, 0xD2, 0xAD, 0xC1, 0x44, 0xC9, 0x20)).Vendor == Vendor.Flock);
        Check(Ble(S(6, 0xFB, 0x34, 0x9B, 0x5F, 0x80, 0, 0, 0x80, 0, 0x10, 0, 0, 0, 0x30, 0, 0)).Vendor == Vendor.FlockAudio); // Flock gunshot 0x3000
        Check(Signatures.Mac(0xD411D6000000).Vendor == Vendor.Gunshot);                          // ShotSpotter / SoundThinking
        Check(Signatures.Mac(0x0CBF15000000) is { Vendor: Vendor.Alpr, Conf: 70 });              // Genetec ALPR
        Check(Signatures.Mac(0x00173D000000).Vendor == Vendor.Alpr); Check(Signatures.Mac(0x0024AE000000).Vendor == Vendor.Alpr);
        Check(Signatures.Mac(0x145AFC000000).Vendor == Vendor.Flock);                            // new Flock OUI
        Check(Signatures.Mac(0xE4AAEA801234) is { Vendor: Vendor.Flock, Conf: 70 }); Check(!Signatures.Mac(0xE4AAEA901234).Found); // Flock MAC block
        Check(Signatures.Mac(0xE0DADC000000).Vendor == Vendor.Radio);                            // Kenwood LMR
        Check(Signatures.Mac(0x002437000000).Vendor == Vendor.Motorola);                         // new Motorola OUI
        Check(Signatures.Mac(0x882985000000).Vendor == Vendor.Drone); Check(Signatures.Mac(0x00267E000000).Vendor == Vendor.Drone);
        Check(Signatures.Name(Vendor.Glasses) == "Recording Glasses"); Check(Signatures.Name(Vendor.Gunshot) == "Gunshot Sensor");
        Check(Signatures.Name(Vendor.Alpr) == "ALPR Camera Detected"); Check(Signatures.Name(Vendor.Radio) == "Police Radio");
        { var md = new Detector(new Settings()); ulong mm = 0x4CCC34010203;   // Motorola radio now alerts (conf 60) after two sightings
          md.Observe(mm, Signatures.Mac(mm), -70, "", 1000); md.Observe(mm, Signatures.Mac(mm), -70, "", 1300);
          Check(md.Evaluate(1300).State == State.Detected); }
        var r = new Random(1);
        for (int i = 0; i < 50000; i++) { var b = new byte[r.Next(40)]; r.NextBytes(b); Ble(((byte)r.Next(256), b), ((byte)r.Next(1, 23), b)); }

        var c = new Settings(); var d = new Detector(c); long t = 1000;
        Check(d.Confidence(Signatures.Mac(pv)) == 40); Check(d.Confidence(Signatures.Mac(zep)) == 40);
        Check(d.Evaluate(t).State == State.Clear);
        d.Observe(ax, Signatures.Mac(ax), -88, "", t); Check(d.Evaluate(t).State == State.Detected);
        int flips = 0; State prev = State.Detected;
        void Step(int rssi) { t += 300; d.Observe(ax, Signatures.Mac(ax), rssi, "", t); State s = d.Evaluate(t).State; if (s != prev) { flips++; prev = s; } }
        for (int x = -88; x <= -50; x += 2) Step(x);
        Check(prev == State.Close && flips == 1); Check(d.List(t)[0].Trend == Trend.Closing);
        for (int i = 0; i < 40; i++) Step(i % 2 == 1 ? -63 : -68);
        Check(flips == 1); Check(d.Evaluate(t + 6000).State == State.Detected); Check(d.Evaluate(t + 13000).State == State.Clear);
        d.Reset(); d.Observe(rt, Signatures.Mac(rt), -50, "", 1); d.Observe(rt, Signatures.Mac(rt), -50, "", 2);
        Check(d.Evaluate(3) is { State: State.Clear, Possible: Vendor.Router }); c.RouterAlerts = true; Check(d.Evaluate(4).State == State.Close); c.RouterAlerts = false;
        d.Reset(); d.Observe(fl, Signatures.Mac(fl), -50, "", 1); d.Observe(fl, Signatures.Mac(fl), -50, "", 2);
        Check(d.Evaluate(3) is { State: State.Clear, Camera: not null, Best: null }); c.FlockAlerts = false; Check(d.Evaluate(4).Camera == null && d.List(4).Count == 0); c.FlockAlerts = true;
        c.Ignored.Add(fl); Check(d.Evaluate(5).Camera == null); d.Observe(fl, Signatures.Mac(fl), -50, "", 6); Check(d.List(7).Count == 0);
        d.Reset(); for (int i = 0; i < 300; i++) d.Observe(0x0025DF000000UL + (ulong)i, Signatures.Mac(ax), -70, "", 100 + i); Check(d.List(400).Count == 64);
        for (int l = 1; l <= 100; l++) Check(Detector.FlashInterval(l) <= Detector.FlashInterval(l - 1) && Detector.FlashInterval(l) >= 170);
        for (int x = -30; x >= -110; x--) { var (a, b) = Detector.DistanceBand(x); Check(a < b && a >= 5 && b <= 1000); }
        // Axon Signal: service data FE6C with 24 bytes, for up to about 30 seconds
        byte[] sig = [0x6C, 0xFE, .. Enumerable.Range(1, 24).Select(i => (byte)i)];
        Match sm = Ble(S(0x16, sig)); Check(sm is { Vendor: Vendor.Axon, Conf: 80, Signal: true });
        Check(!Ble(S(0x16, sig[..25])).Signal); Check(!Ble(S(0x16, [0x6B, 0xFE, .. sig[2..]])).Signal); Check(!Ble(S(0x16, [0x6C, 0xFE, .. "BWCDEVICE"u8, .. new byte[15]])).Signal); Check(!Ble(S(0xFF, 0x4D, 3, 1, 2)).Signal);
        c = new Settings(); d = new Detector(c);
        d.Observe(rnd, sm, -80, "", 1000); Check(d.Evaluate(1001) is { State: State.Detected, Signal: true } && d.List(1001)[0].Name(1001) == "Emergency Vehicle Alert");
        d.Observe(ax, Signatures.Mac(ax), -50, "", 1002); d.Observe(ax, Signatures.Mac(ax), -50, "", 1003); Check(d.Evaluate(1004) is { State: State.Close, Signal: true } q && q.Best!.Mac == rnd);
        Check(!d.Evaluate(9500).Signal);
        d.Reset(); t = 5000; for (; t <= 35000; t += 500) { d.Observe(rnd, sm, -80, "", t); Check(d.Evaluate(t).Signal); }
        for (; t <= 60000; t += 500) d.Observe(rnd, sm, -80, "", t);
        Check(d.Evaluate(t) is { Signal: false, State: State.Detected });

        // Sirens against made-up road noise, and sounds that must stay quiet
        SirenKind Hear(double seconds, Action<float[], double> add, out double at, Func<double, bool>? own = null)
        {
            var ear = new SirenDetector { OwnTone = own };
            var noise = new Random(5);
            var buf = new float[800];
            double low = 0;
            for (at = 0; at < seconds; at += 0.05)
            {
                for (int i = 0; i < buf.Length; i++) { double w = noise.NextDouble() * 2 - 1; low += 0.06 * (w - low); buf[i] = (float)(low * 0.2 + w * 0.004); }
                add(buf, at);
                ear.Feed(buf);
                if (ear.Kind != SirenKind.None) return ear.Kind;
            }
            return SirenKind.None;
        }
        static void Tone(float[] b, double at, double hz, float v) { for (int i = 0; i < b.Length; i++) b[i] += v * (float)Math.Sin(2 * Math.PI * hz * (at + i / (double)SirenDetector.Rate)); }
        foreach (double hz in new[] { 0.18, 0.25, 0.4 }) { var v = new SirenVoice(hz); Check(Hear(12, (b, _) => v.Add(b, 0.03f), out double at) == SirenKind.Wail && at < 9); }
        foreach (double hz in new[] { 2.5, 3, 4 }) { var v = new SirenVoice(hz); Check(Hear(12, (b, _) => v.Add(b, 0.05f), out double at) == SirenKind.Yelp && at < 4); }
        Check(Hear(60, (_, _) => { }, out _) == SirenKind.None);
        Check(Hear(20, (b, at) => Tone(b, at, 1000, 0.05f), out _) == SirenKind.None);                             // steady horn
        Check(Hear(20, (b, at) => { if (at % 1 < 0.5) Tone(b, at, 1200, 0.05f); }, out _) == SirenKind.None);      // backup beeper
        static bool Own(double f) => Math.Abs(f - 1750) < 75;
        Check(Hear(20, (b, at) => { if (at % 0.2 < 0.09) Tone(b, at, 1750, 0.1f); }, out _, Own) == SirenKind.None); // our own beeps
        var mixed = new SirenVoice(0.25); Check(Hear(15, (b, at) => { mixed.Add(b, 0.03f); if (at % 0.35 < 0.09) Tone(b, at, 1750, 0.1f); }, out _, Own) == SirenKind.Wail);
        var fade = new SirenDetector(); var fv = new SirenVoice(0.3); var fb = new float[800];
        for (int i = 0; i < 200; i++) { Array.Clear(fb); fv.Add(fb, 0.03f); fade.Feed(fb); }
        Check(fade.Kind == SirenKind.Wail); Array.Clear(fb); for (int i = 0; i < 160; i++) fade.Feed(fb); Check(fade.Kind == SirenKind.None);
        File.WriteAllLines(file, [$"{n} checks, {bad.Count} failed", .. bad]);
        return bad.Count == 0 ? 0 : 1;
    }

    /// <summary>Counts what the radios hear. Writes totals only, no addresses or names.</summary>
    public static void Listen(int seconds, string file)
    {
        using var radio = new Radio { UseWifi = true };
        using var mic = new Microphone { Enabled = true };
        radio.Start();
        mic.Start();
        Thread.Sleep(seconds * 1000);
        File.WriteAllLines(file, [
            $"Bluetooth: {radio.BluetoothOn}, {radio.BluetoothNote}", $"Wi-Fi: {radio.WifiOn}, {radio.WifiNote}", $"Microphone: {mic.On}, {mic.Note}, siren {mic.Siren.Kind}",
            $"Signals heard in {seconds} s: {Interlocked.Read(ref radio.Heard)}",
            "Matches: " + string.Join(", ", radio.Found.GroupBy(f => (f.Match.Vendor, f.Source)).Select(g => $"{g.Key.Vendor} by {g.Key.Source} x{g.Count()}"))]);
    }
}
