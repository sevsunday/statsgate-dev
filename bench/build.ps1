# TEST BENCH ONLY. Builds the fake game, the fake Extra Utilities 2 and the stress test.
param([string]$src, [string]$ref)
$ErrorActionPreference = 'Stop'; $PSNativeCommandUseErrorActionPreference = $true
$b = $PSScriptRoot
New-Item -ItemType Directory -Force gen, exu, game210, game208, game211 | Out-Null
(Get-Content "$ref/include/ScriptUtils.h" -Raw).Replace('__declspec( dllimport )', '__declspec( dllexport )') | Set-Content gen/ScriptUtils.h
Copy-Item "$ref/include/AiCmds.h" gen/
$manifest = "/MANIFEST:EMBED", "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='x86' publicKeyToken='6595b64144ccf1df' language='*'"
foreach ($v in @(@(210, 2), @(208, 0), @(211, 1))) {
  $d = "game$($v[0])"
  (Get-Content "$b/game.rc.in" -Raw).Replace('@MINOR@', "$($v[0])").Replace('@PATCH@', "$($v[1])") | Set-Content "$d/game.rc"
  rc /nologo /fo "$d/game.res" "$d/game.rc"
  cl /nologo /std:c++latest /EHsc /MD /O2 /utf-8 /wd4273 "/DBENCH_MINOR=$($v[0])" "/DBENCH_PATCH=$($v[1])" /Igen "/Fo$d/" "$b/fakegame.cpp" "$d/game.res" user32.lib /link "/OUT:$d/battlezone2.exe" @manifest
}
$version = [regex]::Match((Get-Content "$src/include/ExtraUtils.h" -Raw), 'HEADER_VERSION = "([\d.]+)"').Groups[1].Value
"#define BENCH_EXU_VERSION `"$version`"" | Set-Content gen/exu_version.h
cl /nologo /std:c++latest /EHsc /MD /O2 /utf-8 /LD "/I$ref/include" /Igen "/Foexu/" "$b/fakeexu.cpp" user32.lib advapi32.lib "$ref/lib/battlezone2.lib" /link /OUT:exu/ExtraUtilities2.dll /IMPLIB:exu/x.lib
cl /nologo /std:c++latest /EHsc /MD /O2 "/I$src/statsrecorder" "/I$src/include" "$b/guard.cpp" "$src/statsrecorder/thread_guard.cpp" /Fe:guard.exe
"Needed by the recorder but not in the fakes:"
$need = (dumpbin /nologo /imports:battlezone2.exe "$src/build/x86-release/bin/statsgate.dll") + (dumpbin /nologo /imports:ExtraUtilities2.dll "$src/build/x86-release/bin/statsgate.dll") | Select-String '\?\w+@\S+' | ForEach-Object { $_.Matches[0].Value }
$have = (dumpbin /nologo /exports game210/battlezone2.exe) + (dumpbin /nologo /exports exu/ExtraUtilities2.dll) | Select-String '\?\w+@\S+' | ForEach-Object { $_.Matches[0].Value }
$need | Where-Object { $_ -notin $have }
