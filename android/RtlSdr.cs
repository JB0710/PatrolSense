// RTL-SDR USB-OTG check. Confirms the phone sees an RTL-SDR dongle over USB-C OTG,
// requests USB permission, opens it, reads its descriptors, and does a best-effort
// register read to show the RTL2832U chip actually responds. It does NOT stream samples
// -- a full tuner/IQ test would mean porting the whole SDR driver (librtlsdr). Listens
// only; it never transmits.
using Android.App;
using Android.Content;
using Android.Hardware.Usb;
using Android.Widget;

namespace PatrolSense;

public partial class MainActivity
{
    const string ActionUsbPermission = "com.jb0710.patrolsense.USB_PERMISSION";
    // Vendor 0x0BDA is Realtek; these are the RTL2832U product IDs used by RTL-SDR dongles.
    static readonly int[] RtlProductIds = { 0x2832, 0x2838, 0x2839, 0x283A };
    UsbReceiver? usbReceiver;

    public string RtlSdrNote { get; private set; } = "Tap to check";

    UsbDevice? FindRtlSdr(UsbManager mgr, out string seen)
    {
        var others = new System.Collections.Generic.List<string>();
        UsbDevice? match = null;
        foreach (var d in mgr.DeviceList!.Values)
        {
            if (d.VendorId == 0x0BDA && System.Array.IndexOf(RtlProductIds, d.ProductId) >= 0) { match = d; break; }
            if (d.VendorId == 0x0BDA) match = d;   // any Realtek device on OTG is almost certainly the dongle
            else others.Add($"{d.VendorId:X4}:{d.ProductId:X4}");
        }
        seen = others.Count > 0 ? string.Join(", ", others) : "(none)";
        return match;
    }

    public void CheckRtlSdr()
    {
        try
        {
            var mgr = (UsbManager?)GetSystemService(UsbService);
            if (mgr == null) { SetRtl("No USB host", "This phone reports no USB host support."); return; }

            var dev = FindRtlSdr(mgr, out string seen);
            if (dev == null)
            {
                SetRtl("Not detected", $"No RTL-SDR found over USB-C OTG. Check the OTG adapter/cable and that the dongle is seated. Other USB devices seen: {seen}.");
                return;
            }

            if (!mgr.HasPermission(dev))
            {
                usbReceiver ??= new UsbReceiver(this);
                try { RegisterReceiver(usbReceiver, new IntentFilter(ActionUsbPermission), ReceiverFlags.NotExported); }
                catch (Java.Lang.Exception) { }
                var flags = PendingIntentFlags.UpdateCurrent;
                if ((int)Android.OS.Build.VERSION.SdkInt >= 31) flags |= PendingIntentFlags.Mutable;
                var pi = PendingIntent.GetBroadcast(this, 0, new Intent(ActionUsbPermission).SetPackage(PackageName), flags);
                SetRtl("Asking...", "Allow the USB permission prompt for the RTL-SDR, and the result will refresh.");
                mgr.RequestPermission(dev, pi);
                return;
            }

            OpenAndProbe(mgr, dev);
        }
        catch (Java.Lang.Exception e) { SetRtl("Error", "USB error: " + (e.Message ?? "unknown")); }
    }

    void OpenAndProbe(UsbManager mgr, UsbDevice dev)
    {
        UsbDeviceConnection? conn = null;
        try
        {
            string vidpid = $"{dev.VendorId:X4}:{dev.ProductId:X4}";
            conn = mgr.OpenDevice(dev);
            if (conn == null) { SetRtl("Open failed", $"Found an RTL-SDR ({vidpid}) but Android would not open it -- another app may be holding it."); return; }

            string product = dev.ProductName ?? "RTL-SDR";
            string mfr = dev.ManufacturerName ?? "";
            string sn = "";
            try { sn = dev.SerialNumber ?? ""; } catch (Java.Lang.Exception) { }
            int ifaces = dev.InterfaceCount;

            string probe;
            try
            {
                var iface = dev.GetInterface(0);
                if (conn.ClaimInterface(iface, true))
                {
                    var buf = new byte[1];
                    // librtlsdr register read: USB block (1) in the high byte of index, USB_SYSCTL (0x2000)
                    // as value. Reads use index = block<<8 (writes OR in 0x10). Best-effort liveness check.
                    int r = conn.ControlTransfer((UsbAddressing)0xC0, 0, 0x2000, 0x0100, buf, buf.Length, 1000);
                    probe = r >= 0 ? $"RTL2832U responded (SYSCTL=0x{buf[0]:X2})" : $"opened, register read returned {r}";
                    conn.ReleaseInterface(iface);
                }
                else probe = "opened, but interface 0 was busy";
            }
            catch (Java.Lang.Exception e) { probe = "opened, probe error: " + (e.Message ?? ""); }

            string title = string.IsNullOrEmpty(mfr) ? product : $"{mfr} {product}";
            string detail = $"RTL-SDR detected and opened.\n{title}\nUSB {vidpid} - {ifaces} interface(s)"
                + (sn != "" ? $"\nSerial {sn}" : "") + $"\nChip probe: {probe}";
            SetRtl(product, detail);
        }
        catch (Java.Lang.Exception e) { SetRtl("Error", "USB error: " + (e.Message ?? "unknown")); }
        finally { try { conn?.Close(); } catch (Java.Lang.Exception) { } }
    }

    void SetRtl(string shortNote, string detail)
    {
        RtlSdrNote = shortNote;
        try { Log("RTL-SDR: " + detail.Replace("\n", " | ")); } catch (System.Exception) { }
        RunOnUiThread(() => { try { Toast.MakeText(this, detail, ToastLength.Long)?.Show(); } catch (Java.Lang.Exception) { } });
    }

    sealed class UsbReceiver : BroadcastReceiver
    {
        readonly MainActivity owner;
        public UsbReceiver(MainActivity o) { owner = o; }
        public override void OnReceive(Context? context, Intent? intent)
        {
            if (intent?.Action != ActionUsbPermission) return;
            bool granted = intent.GetBooleanExtra(UsbManager.ExtraPermissionGranted, false);
            var dev = intent.GetParcelableExtra(UsbManager.ExtraDevice) as UsbDevice;
            if (granted && dev != null)
            {
                var mgr = (UsbManager?)owner.GetSystemService(UsbService);
                if (mgr != null) owner.OpenAndProbe(mgr, dev);
            }
            else owner.SetRtl("Denied", "USB permission was denied for the RTL-SDR.");
        }
    }
}
