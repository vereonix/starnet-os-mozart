# The phone's USB line on the build PC, handed to Node (5 Dec 2026). Node's core has no serial port, and a COM port opened as a
# plain file on Windows lets a read block every write; .NET's SerialPort reads and writes at once. This opens the COM
# port, takes one connection on 127.0.0.1:<Port> and copies both ways until either end closes. phone.mjs starts it.
#   powershell -NoProfile -ExecutionPolicy Bypass -File serial-tcp.ps1 -Com COM7 -Port 50123
param([Parameter(Mandatory)][string]$Com, [Parameter(Mandatory)][int]$Port)
$ErrorActionPreference = 'Stop'
try {
  $sp = New-Object System.IO.Ports.SerialPort $Com, 115200
  $sp.DtrEnable = $true; $sp.RtsEnable = $true; $sp.ReadTimeout = -1; $sp.WriteTimeout = 10000
  $sp.Open()
} catch { [Console]::Out.WriteLine("NO $Com $($_.Exception.Message)"); exit 2 }
$l = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, $Port); $l.Start()
[Console]::Out.WriteLine("READY $Com $Port"); [Console]::Out.Flush()
$c = $l.AcceptTcpClient(); $l.Stop(); $c.NoDelay = $true
$ns = $c.GetStream()
$up = $sp.BaseStream.CopyToAsync($ns)
$down = $ns.CopyToAsync($sp.BaseStream)
[void][System.Threading.Tasks.Task]::WaitAny(@($up, $down))
try { $sp.Close() } catch {}
try { $c.Close() } catch {}
