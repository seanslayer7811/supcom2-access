# Installs SupCom2 Access into the game's bin folder (development install from this source tree).
# -Uninstall removes it and puts back anything it replaced.
param([switch]$Uninstall, [string]$GameDir = "C:\Program Files (x86)\Steam\steamapps\common\Supreme Commander 2")
$ErrorActionPreference = 'Stop'
$bin = Join-Path $GameDir 'bin'
$backup = Join-Path $PSScriptRoot 'backup-game-files'
$files = @(
    @{ Src = (Join-Path $PSScriptRoot 'build\xinput1_3.dll'); Name = 'xinput1_3.dll' },
    @{ Src = (Join-Path $PSScriptRoot 'nvda\nvdaControllerClient.dll'); Name = 'nvdaControllerClient.dll' }
)
if (-not (Test-Path (Join-Path $bin 'SupremeCommander2.exe'))) { throw "SupremeCommander2.exe not found in $bin" }
if (Get-Process SupremeCommander2 -ErrorAction SilentlyContinue) { throw 'Close Supreme Commander 2 first.' }
New-Item -ItemType Directory -Force $backup | Out-Null
foreach ($f in $files) {
    $dest = Join-Path $bin $f.Name
    $saved = Join-Path $backup $f.Name
    if ($Uninstall) {
        if (Test-Path $saved) { Copy-Item $saved $dest -Force; Remove-Item $saved; "Restored $($f.Name)" }
        elseif (Test-Path $dest) { Remove-Item $dest -Force; "Removed $($f.Name)" }
    } else {
        if ((Test-Path $dest) -and -not (Test-Path $saved)) {
            # Back up only a file that is not one of ours (ours: same bytes as the source, or the mod's DLL).
            $mine = ((Get-FileHash $dest).Hash -eq (Get-FileHash $f.Src).Hash) -or (Select-String -Path $dest -Pattern 'SupCom2 Access' -SimpleMatch -Quiet)
            if (-not $mine) { Copy-Item $dest $saved; "Backed up existing $($f.Name)" }
        }
        Copy-Item $f.Src $dest -Force; "Installed $($f.Name)"
    }
}

