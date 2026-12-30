using System.IO;
using System.Media;

namespace PatrolSense;

/// <summary>Short tones made in memory, so there are no sound files to carry around.</summary>
public sealed class Sound
{
    readonly SoundPlayer[] beep, close, chime;
    static readonly double[] Volumes = [0.12, 0.7];

    public Sound()
    {
        beep = [.. Volumes.Select(v => Make(v, (1250, 90)))];
        close = [.. Volumes.Select(v => Make(v, (1750, 90)))];
        chime = [.. Volumes.Select(v => Make(v, (880, 130), (1320, 200)))];
    }

    static SoundPlayer Make(double volume, params (int Hz, int Ms)[] notes)
    {
        const int rate = 44100;
        var pcm = new List<short>();
        foreach (var (hz, ms) in notes)
        {
            int n = rate * ms / 1000;
            for (int i = 0; i < n; i++)
            {
                double edge = Math.Min(1, Math.Min(i, n - i) / (rate * 0.006));      // soft start and end, no clicks
                double t = 2 * Math.PI * hz * i / rate;
                pcm.Add((short)(32000 * volume * edge * (0.8 * Math.Sin(t) + 0.2 * Math.Sin(2 * t))));
            }
        }
        var ms2 = new MemoryStream();
        var w = new BinaryWriter(ms2);
        int bytes = pcm.Count * 2;
        w.Write("RIFF"u8); w.Write(36 + bytes); w.Write("WAVEfmt "u8); w.Write(16); w.Write((short)1); w.Write((short)1);
        w.Write(rate); w.Write(rate * 2); w.Write((short)2); w.Write((short)16); w.Write("data"u8); w.Write(bytes);
        foreach (short s in pcm) w.Write(s);
        ms2.Position = 0;
        var p = new SoundPlayer(ms2);
        p.Load();
        return p;
    }

    static long playedAt = long.MinValue / 2;
    /// <summary>True for a pitch PatrolSense itself is making right now, so it can't mistake its own beeps for a siren.</summary>
    public static bool IsPlaying(double hz) => Environment.TickCount64 - Interlocked.Read(ref playedAt) < 800
        && (Math.Abs(hz - 1250) < 75 || Math.Abs(hz - 1750) < 75 || Math.Abs(hz - 880) < 75 || Math.Abs(hz - 1320) < 75);

    static void Play(SoundPlayer[] set, int level) { if (level <= 0) return; Interlocked.Exchange(ref playedAt, Environment.TickCount64); try { set[level - 1].Play(); } catch (InvalidOperationException) { } }
    public void Beep(int level) => Play(beep, level);
    public void Close(int level) => Play(close, level);
    public void Chime(int level) => Play(chime, level);
}
