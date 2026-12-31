// Companion link to the ESP32-DIV board. TRANSMIT ONLY, and only what the board can't hear itself:
// a BLE advertisement carrying this PC's status byte (siren flag and proximity) plus the local time,
// so the board can relay a siren its own hardware has no microphone for, and set its clock for the
// 30-day SD log. The format matches the Android app and the board's parser exactly:
//   manufacturer data, company 0xFFFF: 'P' 'S' 'C' 'O' <status> <localEpoch:4 LE>
// Status bits: 0-1 state, 2 camera, 3 drone, 4 siren. We never connect and never receive.
using Windows.Devices.Bluetooth.Advertisement;
using Windows.Storage.Streams;

namespace PatrolSense;

public sealed class Companion : IDisposable
{
    readonly BluetoothLEAdvertisementPublisher pub = new();
    byte last = 0xFF;
    long refreshedAt;
    bool running;

    /// <summary>Broadcast the current status. Re-publishes on a status change, and at least every 30 s
    /// so the board's clock stays fresh. Cheap to call every tick; it no-ops when nothing changed.</summary>
    public void Update(byte status)
    {
        long nowMs = Environment.TickCount64;
        if (running && status == last && nowMs - refreshedAt < 30000) return;
        last = status;
        refreshedAt = nowMs;

        // Local Unix seconds (this PC's UTC offset folded in), so the board shows local time and ages its log.
        long local = DateTimeOffset.Now.ToUnixTimeSeconds() + (long)DateTimeOffset.Now.Offset.TotalSeconds;
        var w = new DataWriter();
        w.WriteBytes([(byte)'P', (byte)'S', (byte)'C', (byte)'O', status,
                      (byte)local, (byte)(local >> 8), (byte)(local >> 16), (byte)(local >> 24)]);

        try
        {
            pub.Stop();
            pub.Advertisement.ManufacturerData.Clear();
            pub.Advertisement.ManufacturerData.Add(new BluetoothLEManufacturerData { CompanyId = 0xFFFF, Data = w.DetachBuffer() });
            pub.Start();
            running = true;
        }
        catch (Exception) { running = false; }   // adapter without peripheral/advertising support
    }

    public void Stop()
    {
        if (!running) return;
        try { pub.Stop(); } catch (Exception) { }
        running = false;
        last = 0xFF;
    }

    public void Dispose() => Stop();
}
