# Every port of every USB hub on this PC as the hub itself sees it (6 Dec 2026, the fourth start on the phone: two cables
# gave the phone a valid session and the build PC nothing at all, and only the hubs' own answer showed that no port felt it).
# What is connected, at what speed, its USB id, and a port whose device failed to enumerate; for the phone (0525) its
# device class and each interface, which showed Windows taking its two ports as one. Read only: the hub driver's own
# query IOCTLs, as USBView uses. Called by phone.mjs find. Windows PowerShell 5.1.
$src = @'
using System;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
public static class UsbPorts {
  [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
  static extern SafeFileHandle CreateFile(string n, uint a, uint s, IntPtr sa, uint c, uint f, IntPtr t);
  [DllImport("kernel32.dll", SetLastError = true)]
  static extern bool DeviceIoControl(SafeFileHandle h, uint code, byte[] inb, int inl, byte[] outb, int outl, out int ret, IntPtr ov);
  static readonly string[] St = { "nothing", "connected", "FAILED ENUMERATION", "GENERAL FAILURE", "OVERCURRENT", "NOT ENOUGH POWER", "NOT ENOUGH BANDWIDTH", "HUB NESTED TOO DEEP", "IN LEGACY HUB", "ENUMERATING", "RESET" };
  static readonly string[] Sp = { "low", "full", "high", "super" };
  public static string Hub(string path) {
    var h = CreateFile(path, 0x40000000, 2, IntPtr.Zero, 3, 0, IntPtr.Zero);
    if (h.IsInvalid) return "  cannot open (" + Marshal.GetLastWin32Error() + ")\n";
    using (h) {
      var ni = new byte[76]; int r;
      if (!DeviceIoControl(h, 0x220408, ni, ni.Length, ni, ni.Length, out r, IntPtr.Zero)) return "  no node info (" + Marshal.GetLastWin32Error() + ")\n";
      int ports = ni[4 + 2];   // NodeType (4), then USB_HUB_DESCRIPTOR: bLength, bDescriptorType, bNumberOfPorts
      var sb = new System.Text.StringBuilder();
      for (int p = 1; p <= ports; p++) {
        var b = new byte[512]; BitConverter.GetBytes(p).CopyTo(b, 0);
        if (!DeviceIoControl(h, 0x220448, b, b.Length, b, b.Length, out r, IntPtr.Zero)) { sb.AppendLine("  port " + p + ": no answer (" + Marshal.GetLastWin32Error() + ")"); continue; }
        int st = BitConverter.ToInt32(b, 31), sp = b[23], vid = BitConverter.ToUInt16(b, 12), pid = BitConverter.ToUInt16(b, 14);
        if (st == 0) continue;
        sb.AppendLine("  port " + p + ": " + (st < St.Length ? St[st] : "status " + st) + (st == 1 ? ", " + (sp < Sp.Length ? Sp[sp] : "?") + " speed, " + vid.ToString("X4") + ":" + pid.ToString("X4") + (b[24] != 0 ? " (a hub)" : "") : ""));
        if (vid == 0x0525) {
          sb.AppendLine("  device class " + b[8].ToString("X2") + "/" + b[9].ToString("X2") + "/" + b[10].ToString("X2") + ", configurations " + b[21]);
          var q = new byte[12 + 512]; BitConverter.GetBytes(p).CopyTo(q, 0); q[4] = 0x80; q[5] = 6; q[6] = 0; q[7] = 2; BitConverter.GetBytes((ushort)512).CopyTo(q, 10);
          if (DeviceIoControl(h, 0x220410, q, q.Length, q, q.Length, out r, IntPtr.Zero)) {
            int tot = BitConverter.ToUInt16(q, 12 + 2); sb.AppendLine("  config: " + tot + " bytes, " + q[12 + 4] + " interfaces");
            for (int i = 12; i < 12 + Math.Min(tot, 500) && q[i] > 0; i += q[i]) {
              if (q[i + 1] == 4) sb.AppendLine("    interface " + q[i + 2] + " class " + q[i + 5].ToString("X2") + "/" + q[i + 6].ToString("X2") + "/" + q[i + 7].ToString("X2") + ", " + q[i + 4] + " endpoints");
              if (q[i + 1] == 11) sb.AppendLine("    IAD: interfaces " + q[i + 2] + " to " + (q[i + 2] + q[i + 3] - 1) + ", class " + q[i + 4].ToString("X2"));
            }
          } else sb.AppendLine("  config: no answer (" + Marshal.GetLastWin32Error() + ")");
        }
      }
      return sb.ToString();
    }
  }
}
'@
Add-Type -TypeDefinition $src
Get-PnpDevice -PresentOnly -Class USB | Where-Object { $_.FriendlyName -match 'hub' } | ForEach-Object {
  $path = '\\?\' + ($_.InstanceId -replace '\\', '#') + '#{f18a0e88-c30c-11d0-8815-00a0c906bed8}'
  $_.FriendlyName + '  [' + $_.InstanceId + ']'
  [UsbPorts]::Hub($path)
}
