<#
Starts Battlezone through Steam, runs a local build of statslauncher.exe, and checks
that the recorder loads and the game stays up. It does not host or play a match.

  powershell -ExecutionPolicy Bypass -File scripts\test-in-game.ps1
  -Preset x86-debug   test the debug build instead
  -CheckOnly          only compare versions, don't start the game
  -Force              start the game even if the version check fails

Exit codes: 0 passed, 1 failed, 2 blocked (the test could not run).
It refuses to run if Battlezone is already open, and only closes the game it started.
#>
param(
    [string]$Preset = 'x86-release',
    [switch]$CheckOnly,
    [switch]$Force,
    [int]$WatchSeconds = 15
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$bin = Join-Path $repo "build\$Preset\bin"
$exuId = '3515140097'

function Say($state, $text) { Write-Host ("[{0}] {1}" -f $state, $text) }
function Stop-Blocked($text) { Say 'BLOCKED' $text; exit 2 }

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class BzWin {
    delegate bool EnumProc(IntPtr h, IntPtr p);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowW(string c, string t);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr p);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr h, EnumProc cb, IntPtr p);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    public static uint GamePid() {
        uint pid = 0; IntPtr h = FindWindowW("BZCC Main Window", null);
        if (h != IntPtr.Zero) GetWindowThreadProcessId(h, out pid);
        return pid;
    }
    public static void CloseGame() {
        IntPtr h = FindWindowW("BZCC Main Window", null);
        if (h != IntPtr.Zero) PostMessageW(h, 0x0010, IntPtr.Zero, IntPtr.Zero);
    }
    // Text of any message box owned by the process
    public static string[] Dialogs(uint pid) {
        var found = new List<string>();
        EnumWindows((h, p) => {
            uint owner; GetWindowThreadProcessId(h, out owner);
            var cls = new StringBuilder(64); GetClassNameW(h, cls, 64);
            if (owner == pid && cls.ToString() == "#32770") {
                var title = new StringBuilder(256); GetWindowTextW(h, title, 256);
                var body = new StringBuilder();
                EnumChildWindows(h, (c, q) => {
                    var t = new StringBuilder(2048); GetWindowTextW(c, t, 2048);
                    if (t.Length > 3) body.Append(t).Append(' ');
                    return true;
                }, IntPtr.Zero);
                found.Add(title + ": " + body.ToString().Trim());
            }
            return true;
        }, IntPtr.Zero);
        return found.ToArray();
    }
}
'@

# Modules of a 32-bit process have to be listed from a 32-bit shell
function Get-Modules32($id) {
    $ps = "$env:windir\SysWOW64\WindowsPowerShell\v1.0\powershell.exe"
    & $ps -NoProfile -Command "try { (Get-Process -Id $id -ErrorAction Stop).Modules | ForEach-Object { `$_.FileName } } catch {}"
}

# --- 1. Can this test work at all? ---
foreach ($name in 'statslauncher.exe', 'statsgate.dll') {
    if (-not (Test-Path "$bin\$name")) { Stop-Blocked "$bin\$name is missing. Build the $Preset preset first." }
}

$steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath -replace '/', '\'
$game = "$steam\steamapps\common\BZ2R\battlezone2.exe"
$exu = "$steam\steamapps\workshop\content\624970\$exuId"
if (-not (Test-Path $game)) { Stop-Blocked "Battlezone was not found at $game" }
if (-not (Test-Path "$exu\Bin\ExtraUtilities2.dll")) { Stop-Blocked 'Extra Utilities 2 is not installed.' }

$v = (Get-Item $game).VersionInfo
$minor = $v.FileBuildPart; $patch = $v.FilePrivatePart
Say 'INFO' "Battlezone $($v.FileVersion), build preset $Preset"

$pattern = 'HEADER_VERSION = "([^"]+)"'
$ours = [regex]::Match((Get-Content "$repo\include\ExtraUtils.h" -Raw), $pattern).Groups[1].Value
$theirs = [regex]::Match((Get-Content "$exu\Include\ExtraUtils.h" -Raw), $pattern).Groups[1].Value
$problems = @()
if ($ours -ne $theirs) { $problems += "This repo expects Extra Utilities 2 $ours, but $theirs is installed." }

# Extra Utilities 2 ends the game on any version it has no offsets for. The supported
# list comes from its source, which can be newer than the installed Workshop copy.
try {
    $src = (Invoke-WebRequest -UseBasicParsing -TimeoutSec 20 'https://raw.githubusercontent.com/VTrider/ExtraUtilities2/main/include/Offsets.h').Content
    $supported = @([regex]::Matches($src, 'minorVersion == (\d+) && exu2::GetGamePatchVersion\(\) == (\d+)') |
        ForEach-Object { "$($_.Groups[1].Value).$($_.Groups[2].Value)" })
    if (-not $supported) { Say 'WARN' 'Could not read the supported versions. The Extra Utilities 2 source may have changed.' }
    elseif ($supported -notcontains "$minor.$patch") {
        $problems += "Extra Utilities 2 does not support game version $minor.$patch (it supports $($supported -join ', ')). The recorder will crash the game."
    }
} catch { Say 'WARN' 'Could not download the supported versions, so that check was skipped.' }

foreach ($p in $problems) { Say 'PROBLEM' $p }
if (-not $problems) { Say 'OK' 'Versions match' }
if ($CheckOnly) { if ($problems) { exit 2 } else { exit 0 } }
if ($problems -and -not $Force) { Stop-Blocked 'Battlezone was not started. Use -Force to run anyway.' }
if (Get-Process battlezone2 -ErrorAction SilentlyContinue) { Stop-Blocked 'Battlezone is already open. Close it first.' }

# --- 2. Start the game and wait for the main menu ---
$began = Get-Date
Say 'INFO' 'Starting Battlezone through Steam'
Start-Process "$steam\steam.exe" '-applaunch 624970'

$logs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Battlezone Combat Commander'
function Get-GameLog { Get-ChildItem $logs -Filter 'Battlezone*.log' | Where-Object CreationTime -ge $began | Sort-Object CreationTime | Select-Object -Last 1 }
function Read-GameLog {
    $f = Get-GameLog
    if (-not $f) { return '' }
    # The game keeps the file open, so share it
    $s = [IO.File]::Open($f.FullName, 'Open', 'Read', 'ReadWrite, Delete')
    try { (New-Object IO.StreamReader $s).ReadToEnd() } finally { $s.Dispose() }
}

$gamePid = 0
$deadline = (Get-Date).AddSeconds(120)
while ((Get-Date) -lt $deadline) {
    $gamePid = [BzWin]::GamePid()
    if ($gamePid -and (Read-GameLog) -match 'Entered Shell') { break }
    Start-Sleep -Milliseconds 500
}
if (-not $gamePid) { Stop-Blocked 'The Battlezone window did not appear within 2 minutes.' }
$proc = Get-Process -Id $gamePid
if ((Read-GameLog) -notmatch 'Entered Shell') { Say 'WARN' 'Could not confirm the main menu from the game log. Carrying on.' }
Start-Sleep -Seconds 3
if ($proc.HasExited) { Stop-Blocked 'Battlezone closed before the launcher ran.' }
Say 'OK' 'Battlezone is at the main menu'

# --- 3. Load the recorder and watch the game ---
$failures = @()
$launcher = Start-Process "$bin\statslauncher.exe" -ArgumentList '--quiet' -WorkingDirectory $bin -PassThru
$seen = @{}
$loaded = $false
$end = (Get-Date).AddSeconds($WatchSeconds)
while ((Get-Date) -lt $end -and -not $proc.HasExited) {
    foreach ($id in $launcher.Id, $gamePid) {
        foreach ($d in [BzWin]::Dialogs($id)) { if (-not $seen[$d]) { $seen[$d] = $true; Say 'DIALOG' $d } }
    }
    if (-not $loaded) { $loaded = [bool](Get-Modules32 $gamePid | Where-Object { $_ -eq "$bin\statsgate.dll" }) }
    Start-Sleep -Milliseconds 300
}
foreach ($d in [BzWin]::Dialogs($launcher.Id)) { if (-not $seen[$d]) { $seen[$d] = $true; Say 'DIALOG' $d } }
if (-not $launcher.HasExited) { $launcher.Kill(); $failures += 'The launcher did not finish by itself.' }

if ($seen.Count) { $failures += 'An error box appeared.' }
if ($proc.HasExited) {
    $failures += 'Battlezone closed after the recorder was loaded.'
    Start-Sleep -Seconds 3
    Get-WinEvent -FilterHashtable @{ LogName = 'Application'; ProviderName = 'Application Error'; StartTime = $began } -ErrorAction SilentlyContinue |
        Where-Object Message -match 'battlezone2' | ForEach-Object { Say 'CRASH' (($_.Message -split "`r?`n")[1..3] -join ' ') }
} else {
    if ($loaded) { Say 'OK' 'statsgate.dll is loaded and the game is still running' }
    else { $failures += 'statsgate.dll is not loaded in the game.' }

    # --- 4. Close the game this script started ---
    [BzWin]::CloseGame()
    if (-not $proc.WaitForExit(30000)) { $proc.Kill(); Say 'WARN' 'Battlezone did not close by itself, so it was ended.' }
}

if ($failures) { foreach ($f in $failures) { Say 'FAIL' $f }; exit 1 }
Say 'PASS' 'The recorder loaded and the game stayed up. Recording a match still needs a person.'
exit 0
