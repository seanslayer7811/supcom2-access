# Types keys into the running game as real keystrokes (the game must be in front), then prints the new
# log lines. Usage: tools\keys.ps1 Down Down Enter Wait F2 Ctrl+F12 ...
# Names: Up Down Left Right Enter Space Esc Tab Home End F2 F3 F12 PgUp PgDn, a Ctrl+ or Shift+ prefix, Wait.
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Keys)
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class KI {
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  public static void Key(byte vk, bool up) {
    uint ext = (vk >= 0x21 && vk <= 0x28) ? 1u : 0u;
    keybd_event(vk, (byte)MapVirtualKey(vk, 0), (up ? 2u : 0u) | ext, UIntPtr.Zero);
  }
}
'@
$vk = @{ Up = 0x26; Down = 0x28; Left = 0x25; Right = 0x27; Enter = 0x0D; Space = 0x20; Esc = 0x1B; Tab = 0x09; Home = 0x24; End = 0x23;
         F2 = 0x71; B = 0x42; M = 0x4D; E = 0x45; Q = 0x51; Comma = 0xBC; Period = 0xBE; F3 = 0x72; F10 = 0x79; F11 = 0x7A; F12 = 0x7B; '1' = 0x31; '2' = 0x32; '3' = 0x33; '4' = 0x34; '5' = 0x35; PgUp = 0x21; PgDn = 0x22 }
$log = "$env:LOCALAPPDATA\SupCom2 Access\sc2access.log"
$before = (Get-Content $log).Count
$h = (Get-Process SupremeCommander2).MainWindowHandle
[KI]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
foreach ($k in $Keys) {
    if ($k -eq 'Wait') { Start-Sleep -Milliseconds 2500; continue }
    $mod = $null
    if ($k -match '^(Ctrl|Shift|Alt)\+(.+)$') { $mod = @{ Ctrl = 0x11; Shift = 0x10; Alt = 0x12 }[$Matches[1]]; $k = $Matches[2] }
    if ($mod) { [KI]::Key($mod, $false); Start-Sleep -Milliseconds 60 }
    $code = $vk[$k]; if (-not $code -and $k.Length -eq 1) { $code = [int][char]$k.ToUpper() }
    if (-not $code) { Write-Warning "unknown key $k"; continue }
    [KI]::Key($code, $false); Start-Sleep -Milliseconds 80; [KI]::Key($code, $true)
    if ($mod) { Start-Sleep -Milliseconds 60; [KI]::Key($mod, $true) }
    Start-Sleep -Milliseconds 700
}
Start-Sleep -Milliseconds 800
Get-Content $log | Select-Object -Skip $before | Where-Object { $_ -match 'SPOKEN|FOCUS|CLICK|CRASH' }




