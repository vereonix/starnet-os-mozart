# Starnet: put Microsoft's two Windows Phone 7 USB drivers on this PC (1 Dec).
# Windows Update offers them for the HTC 7 Mozart when asked directly, but its
# Settings page leaves them out of Optional updates, so this asks directly.
# It installs those two and nothing else: each must name the phone's own USB id
# and come from Microsoft. Touches nothing on the phone. -CheckOnly only looks.
# Since 4 Dec also HTC USB Sync for the phone on its bootloader screen (see $wantBoot).
param([switch]$CheckOnly)
$ErrorActionPreference = 'Stop'
$log = Join-Path $env:PUBLIC 'Starnet-Handset-Driver.log'
try { Start-Transcript -Path $log -Force | Out-Null } catch {}
$want = @('usb\vid_045e&pid_04ec&mi_00', 'usb\vid_045e&pid_04ec&mi_01')
# 4 Dec: and the bootloader's own, HTC USB Sync, offered by Windows Update from Microsoft for the phone in its
# bootloader (USB 0BB4:00CE): without it the bootloader screen says Serial, not USB, and the unlock tool cannot reach it
$wantBoot = 'usb\vid_0bb4&pid_00ce'

function Show-Phone {
  $all = @(Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match 'VID_045E&PID_04EC|VID_0BB4&PID_00CE' })
  if (-not $all.Count) { Write-Host '  The phone is NOT plugged in, or is switched off.'; return }
  foreach ($d in $all) { Write-Host ('  {0,-8} {1}  {2}' -f $d.Status, $d.FriendlyName, $d.InstanceId) }
}

try {
  Write-Host ''
  Write-Host ' THE PHONE NOW'
  Show-Phone
  Write-Host ''
  Write-Host ' ASKING WINDOWS UPDATE (up to two minutes)'
  $session = New-Object -ComObject Microsoft.Update.Session
  $found = $session.CreateUpdateSearcher().Search("IsInstalled=0 and Type='Driver'")
  $pick = New-Object -ComObject Microsoft.Update.UpdateColl
  foreach ($u in $found.Updates) {
    $hw = "$($u.DriverHardwareID)".ToLower()
    $phone = ($want -contains $hw) -and $u.DriverProvider -eq 'Microsoft' -and $u.Title -match 'Windows Phone'
    $boot = ($hw -eq $wantBoot) -and $u.DriverProvider -match '^Microsoft' -and $u.Title -match 'HTC USB Sync'
    if ($phone -or $boot) {
      Write-Host ('  FOUND  ' + $u.Title)
      [void]$pick.Add($u)
    }
  }
  if ($pick.Count -eq 0) { Write-Host '  No driver is offered for what is plugged in. Plug the phone in (on, or on its bootloader screen) and run this again.' }
  elseif ($CheckOnly) { Write-Host '  Check only: nothing installed.' }
  else {
    Write-Host ''
    Write-Host ' DOWNLOADING FROM MICROSOFT'
    $d = $session.CreateUpdateDownloader(); $d.Updates = $pick
    Write-Host ('  result ' + $d.Download().ResultCode + ' (2 is good)')
    $ready = New-Object -ComObject Microsoft.Update.UpdateColl
    foreach ($u in $pick) { if ($u.IsDownloaded) { [void]$ready.Add($u) } }
    if ($ready.Count -eq 0) { throw 'Windows Update downloaded no driver.' }
    Write-Host ' INSTALLING'
    $i = $session.CreateUpdateInstaller(); $i.Updates = $ready
    $r = $i.Install()
    for ($n = 0; $n -lt $ready.Count; $n++) {
      $one = $r.GetUpdateResult($n)
      Write-Host ('  {0}: result {1} (2 is good), code 0x{2:X8}' -f $ready.Item($n).Title, $one.ResultCode, $one.HResult)
    }
    if ($r.RebootRequired) { Write-Host '  Windows wants a restart before they work.' }
    & "$env:SystemRoot\System32\pnputil.exe" /scan-devices | Out-Null
    Start-Sleep -Seconds 10
    Write-Host ''
    Write-Host ' THE PHONE AFTER'
    Show-Phone
  }
} catch {
  Write-Host ''
  Write-Host (' DID NOT WORK: ' + $_.Exception.Message)
}
try { Stop-Transcript | Out-Null } catch {}
Write-Host ''
Write-Host ' DONE. You can close this window.'
