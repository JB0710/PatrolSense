// Finds emergency sirens in sound. Pure arithmetic with no Windows calls, so it can be tested anywhere.
namespace PatrolSense;

public enum SirenKind { None, Wail, Yelp }

/// <summary>
/// Follows loud, narrow tones between 450 and 1900 Hz and looks for one that keeps gliding up and
/// down: slowly for a wail, several times a second for a yelp. Steady tones such as horns and backup
/// beepers never swing. Two-tone (hi-lo) horns and tornado sirens are not looked for.
/// </summary>
public sealed class SirenDetector
{
    public const int Rate = 16000;
    public const long HoldMs = 7000;

    readonly Follower slow;
    readonly Rhythm fast;
    double clock;                                   // seconds of sound heard so far
    double lastAt = -1e9;

    public SirenKind Kind { get; private set; }
    /// <summary>0-100 loudness, smoothed. Not a distance.</summary>
    public float Level { get; private set; }
    float slowLevel;                                // lags behind Level, so the gap shows the trend
    public Trend Trend => Kind == SirenKind.None ? Trend.Unknown : Level - slowLevel > 4 ? Trend.Closing : Level - slowLevel < -4 ? Trend.Leaving : Trend.Steady;
    /// <summary>Tones PatrolSense itself is playing, which must not count as a rhythm.</summary>
    public Func<double, bool>? OwnTone { get; set; }

    public SirenDetector()
    {
        slow = new Follower(1024, 512, 70, 4);
        fast = new Rhythm(f => OwnTone?.Invoke(f) == true);
    }

    public void Reset() { slow.Reset(); fast.Reset(); Kind = SirenKind.None; Level = slowLevel = 0; lastAt = -1e9; }

    public void Feed(ReadOnlySpan<float> sound)
    {
        for (int at = 0; at < sound.Length; at += 512)
        {
            var part = sound.Slice(at, Math.Min(512, sound.Length - at));
            clock += part.Length / (double)Rate;
            Note(slow.Feed(part, clock), SirenKind.Wail);
            Note(fast.Feed(part), SirenKind.Yelp);
            if (Kind != SirenKind.None && clock - lastAt > HoldMs / 1000.0) { Kind = SirenKind.None; Level = slowLevel = 0; }
        }
    }

    void Note(float power, SirenKind kind)
    {
        if (power <= 0) return;
        float level = Math.Clamp((10 * MathF.Log10(power) + 60) * 2, 0, 100);      // -60 dB = 0, -10 dB = 100
        if (Kind == SirenKind.None) Level = slowLevel = level;
        else { Level += 0.05f * (level - Level); slowLevel += 0.008f * (level - slowLevel); }
        Kind = kind;
        lastAt = clock;
    }

    sealed class Ridge
    {
        public double Freq, Slope, Born, Seen;
        public float Power;
        public int Misses, Hits;
        // Turning points, found with enough hysteresis that wobble doesn't count.
        public readonly List<(double T, double F)> Turns = [];
        public double Extreme, ExtremeAt;
        public int Direction;
        public readonly List<(double T, double F, float Clear)> Path = [];     // Clear: dB above the surrounding noise
    }

    sealed class Follower(int size, int hop, double reach, int patience)
    {
        const double Low = 450, High = 1900, Swing = 200;
        readonly float[] ring = new float[size];
        readonly float[] window = [.. Enumerable.Range(0, size).Select(i => 0.5f - 0.5f * MathF.Cos(2 * MathF.PI * i / size))];
        readonly float[] re = new float[size], im = new float[size], power = new float[size / 2];
        readonly List<Ridge> ridges = [];
        readonly float[] sorted = new float[(int)(High * size / Rate) - (int)(Low * size / Rate) + 1];
        int fill;

        public void Reset() { ridges.Clear(); fill = 0; Array.Clear(ring); }

        /// <summary>Returns the tone's power when a siren pattern is present, otherwise 0.</summary>
        public float Feed(ReadOnlySpan<float> sound, double now)
        {
            float best = 0;
            while (sound.Length > 0)
            {
                int n = Math.Min(hop - fill, sound.Length);
                Array.Copy(ring, n, ring, 0, size - n);
                sound[..n].CopyTo(ring.AsSpan(size - n));
                sound = sound[n..];
                fill += n;
                if (fill < hop) break;
                fill = 0;
                best = Math.Max(best, Frame(now - sound.Length / (double)Rate));
            }
            return best;
        }

        float Frame(double now)
        {
            for (int i = 0; i < size; i++) { re[i] = ring[i] * window[i]; im[i] = 0; }
            Fft(re, im);
            for (int i = 0; i < power.Length; i++) power[i] = (re[i] * re[i] + im[i] * im[i]) * 16f / size / size + 1e-14f;
            int lo = (int)(Low * size / Rate), hi = lo + sorted.Length - 1;
            Array.Copy(power, lo, sorted, 0, sorted.Length);
            Array.Sort(sorted);
            float floor = sorted[sorted.Length / 2];

            Span<(double F, float P)> peaks = stackalloc (double, float)[5];
            int count = 0;
            for (int i = lo; i <= hi; i++)
            {
                float p = power[i];
                if (p < floor * 12 || p < 1e-8f || p < power[i - 1] || p <= power[i + 1]) continue;
                float a = MathF.Log(power[i - 1]), b = MathF.Log(p), c = MathF.Log(power[i + 1]);
                double f = (i + 0.5 * (a - c) / Math.Min(-1e-6, a - 2 * b + c)) * Rate / size;
                int at = count < peaks.Length ? count++ : peaks.Length;
                for (; at > 0 && peaks[at - 1].P < p; at--) if (at < peaks.Length) peaks[at] = peaks[at - 1];
                if (at < peaks.Length) peaks[at] = (f, p);
            }

            Span<bool> used = stackalloc bool[5];
            float found = 0;
            ridges.Sort((a, b) => b.Hits.CompareTo(a.Hits));                       // the longest-lived tone picks first
            for (int r = ridges.Count - 1; r >= 0; r--) if (ridges[r].Misses > patience) ridges.RemoveAt(r);
            foreach (Ridge r in ridges)
            {
                double want = r.Freq + r.Slope * (r.Misses + 1), gap = reach * (1 + 0.5 * r.Misses);
                int pick = -1;
                for (int i = 0; i < count; i++)
                    if (!used[i] && Math.Abs(peaks[i].F - want) < gap && peaks[i].P > r.Power * 0.01f) { gap = Math.Abs(peaks[i].F - want); pick = i; }
                if (pick < 0) { r.Misses++; continue; }
                used[pick] = true;
                double step = (peaks[pick].F - r.Freq) / (r.Misses + 1);
                r.Slope += 0.5 * (step - r.Slope);
                r.Freq = peaks[pick].F;
                r.Power += 0.3f * (peaks[pick].P - r.Power);
                r.Misses = 0;
                r.Hits++;
                r.Seen = now;
                if (r.Path.Count >= 600) r.Path.RemoveRange(0, 200);
                r.Path.Add((now, r.Freq, 10 * MathF.Log10(peaks[pick].P / floor)));
                Turn(r, now);
                if (IsWail(r, now)) found = Math.Max(found, r.Power);
            }
            for (int i = 0; i < count; i++)
                if (!used[i] && ridges.Count < 24) ridges.Add(new Ridge { Freq = peaks[i].F, Power = peaks[i].P, Born = now, Seen = now, Extreme = peaks[i].F, ExtremeAt = now });
            return found;
        }

        static void Turn(Ridge r, double now)
        {
            if (r.Direction == 0)
            {
                if (Math.Abs(r.Freq - r.Extreme) < Swing) return;
                r.Direction = Math.Sign(r.Freq - r.Extreme);
                r.Turns.Add((r.ExtremeAt, r.Extreme));
            }
            else if ((r.Freq - r.Extreme) * r.Direction <= -Swing)
            {
                r.Turns.Add((r.ExtremeAt, r.Extreme));
                if (r.Turns.Count > 16) r.Turns.RemoveAt(0);
                r.Direction = -r.Direction;
            }
            else if ((r.Freq - r.Extreme) * r.Direction <= 0) return;
            r.Extreme = r.Freq;
            r.ExtremeAt = now;
        }

        // One turn with a long, clean glide on both sides of it.
        bool IsWail(Ridge r, double now)
        {
            int n = r.Turns.Count;
            if (n < 2 || now - r.Turns[^1].T > 6) return false;
            var (from, top, end) = (r.Turns[n - 2], r.Turns[n - 1], (T: r.ExtremeAt, F: r.Extreme));
            double a = top.T - from.T, b = end.T - top.T;
            return a > MinGlide && b > MinGlide && a < 7 && b < 7 && Math.Abs(top.F - from.F) >= 250 && Math.Abs(end.F - top.F) >= Swing
                && IsClean(r, from.T, end.T, Math.Abs(top.F - from.F) + Math.Abs(end.F - top.F));
        }

        // A siren glides: it is heard in nearly every frame, stands well clear of the noise and doesn't backtrack.
        bool IsClean(Ridge r, double from, double to, double net)
        {
            double travel = 0, clear = 0;
            int hits = 0;
            double last = 0;
            foreach (var p in r.Path)
            {
                if (p.T < from || p.T > to) continue;
                if (hits++ > 0) travel += Math.Abs(p.F - last);
                last = p.F;
                clear += p.Clear;
            }
            double heard = hits / ((to - from) * Rate / hop + 1);
            return travel < net * MaxTravel && heard > MinHeard && clear / hits > MinClear;
        }
        const double MaxTravel = 1.2, MinHeard = 0.85, MinClear = 18, MinGlide = 0.7;
    }

    /// <summary>Follows only the strongest tone and asks whether its pitch repeats like clockwork.</summary>
    sealed class Rhythm(Func<double, bool> own)
    {
        const int Size = 512, Hop = 256, Frames = 112, Lo = 14, Hi = 62;            // 1.8 seconds, 440 to 1940 Hz
        readonly float[] ring = new float[Size], re = new float[Size], im = new float[Size], sorted = new float[Hi - Lo + 1];
        readonly float[] window = [.. Enumerable.Range(0, Size).Select(i => 0.5f - 0.5f * MathF.Cos(2 * MathF.PI * i / Size))];
        readonly float[] freq = new float[Frames], clear = new float[Frames], power = new float[Frames];
        int fill, seen;
        const double MinMatch = 0.75, MinClear = 9, MinSpread = 130;

        public void Reset() { fill = seen = 0; Array.Clear(ring); }

        public float Feed(ReadOnlySpan<float> sound)
        {
            float best = 0;
            while (sound.Length > 0)
            {
                int n = Math.Min(Hop - fill, sound.Length);
                Array.Copy(ring, n, ring, 0, Size - n);
                sound[..n].CopyTo(ring.AsSpan(Size - n));
                sound = sound[n..];
                fill += n;
                if (fill < Hop) break;
                fill = 0;
                Frame();
                if (++seen >= Frames && seen % 8 == 0) best = Math.Max(best, Check());
            }
            return best;
        }

        void Frame()
        {
            for (int i = 0; i < Size; i++) { re[i] = ring[i] * window[i]; im[i] = 0; }
            Fft(re, im);
            Array.Copy(freq, 1, freq, 0, Frames - 1);
            Array.Copy(clear, 1, clear, 0, Frames - 1);
            Array.Copy(power, 1, power, 0, Frames - 1);
            int top = Lo;
            float peak = 0;
            for (int i = Lo; i <= Hi; i++)
            {
                float p = (re[i] * re[i] + im[i] * im[i]) * 16f / Size / Size + 1e-14f;
                sorted[i - Lo] = p;
                if (p > peak && !own(i * (double)Rate / Size)) { peak = p; top = i; }
            }
            Array.Sort(sorted);
            freq[^1] = top * (float)Rate / Size;
            power[^1] = peak;
            clear[^1] = peak < 1e-8f ? 0 : 10 * MathF.Log10(peak / sorted[sorted.Length / 3]);
        }

        float Check()
        {
            float mean = freq.Average(), spread = MathF.Sqrt(freq.Average(f => (f - mean) * (f - mean)));
            if (spread < MinSpread || clear.Order().ElementAt(Frames / 5) < MinClear) return 0;
            int smooth = 0;
            for (int i = 1; i < Frames; i++) if (Math.Abs(freq[i] - freq[i - 1]) < 190) smooth++;
            if (smooth < Frames * 0.72) return 0;
            double best = 0;
            int lag = 0;
            for (int k = 10; k <= 34; k++)          // a later lag must beat an earlier one clearly, or two cycles pass for one
            {
                double m = Match(k, mean);
                if (m > best + (lag > 0 && k > lag * 3 / 2 && best > MinMatch ? 0.12 : 0)) { best = m; lag = k; }
            }
            // It must repeat after one cycle and be opposite after half of one.
            return best > MinMatch && lag is > 10 and < 34 && Match(lag / 2, mean) < 0.2 ? power.Average() : 0;
        }

        double Match(int k, float mean)
        {
            double xy = 0, xx = 1e-9, yy = 1e-9;
            for (int i = k; i < Frames; i++)
            {
                double x = freq[i] - mean, y = freq[i - k] - mean;
                xy += x * y; xx += x * x; yy += y * y;
            }
            return xy / Math.Sqrt(xx * yy);
        }
    }

    static void Fft(float[] re, float[] im)
    {
        int n = re.Length;
        for (int i = 1, j = 0; i < n; i++)
        {
            int bit = n >> 1;
            for (; (j & bit) != 0; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) { (re[i], re[j]) = (re[j], re[i]); (im[i], im[j]) = (im[j], im[i]); }
        }
        for (int len = 2; len <= n; len <<= 1)
        {
            float a = -2 * MathF.PI / len, wr = MathF.Cos(a), wi = MathF.Sin(a);
            for (int i = 0; i < n; i += len)
            {
                float cr = 1, ci = 0;
                for (int k = 0; k < len / 2; k++)
                {
                    int p = i + k, q = p + len / 2;
                    float xr = re[q] * cr - im[q] * ci, xi = re[q] * ci + im[q] * cr;
                    re[q] = re[p] - xr; im[q] = im[p] - xi;
                    re[p] += xr; im[p] += xi;
                    (cr, ci) = (cr * wr - ci * wi, cr * wi + ci * wr);
                }
            }
        }
    }
}

/// <summary>Made-up siren sound for the demo and the checks.</summary>
public sealed class SirenVoice(double cyclesPerSecond, double low = 650, double high = 1450)
{
    double t, phase;
    public void Add(Span<float> to, float volume)
    {
        for (int i = 0; i < to.Length; i++)
        {
            t += 1.0 / SirenDetector.Rate;
            double x = 0.5 - 0.5 * Math.Cos(2 * Math.PI * cyclesPerSecond * t);
            phase += 2 * Math.PI * (low + (high - low) * x) / SirenDetector.Rate;
            to[i] += volume * (float)(0.75 * Math.Sin(phase) + 0.2 * Math.Sin(2 * phase) + 0.12 * Math.Sin(3 * phase));
        }
    }
}
