param([switch]$Test)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$vcvars = Get-ChildItem 'C:\Program Files*\Microsoft Visual Studio\2022\*\VC\Auxiliary\Build\vcvars32.bat' |
    Select-Object -First 1
if (-not $vcvars) { throw 'Visual Studio 2022 C++ build tools not found.' }
New-Item -ItemType Directory -Force "$root\build" | Out-Null

function Invoke-Cl([string]$arguments) {
    & $env:ComSpec /c "call `"$($vcvars.FullName)`" >nul && cd /d `"$root\build`" && cl /nologo /W3 /O2 /MT /EHa $arguments"
    if ($LASTEXITCODE) { throw 'Build failed.' }
}

Invoke-Cl "/LD `"$root\native\sanctum_ap.cpp`" /Fe:dinput8.dll /link /DEF:`"$root\native\dinput8.def`""

# Same DLL name as the first game's, so it gets its own folder.
New-Item -ItemType Directory -Force "$root\build\sanctum2" | Out-Null
Invoke-Cl "/LD `"$root\sanctum2\sanctum2_ap.cpp`" /Fo:sanctum2\ /Fe:sanctum2\dinput8.dll /link /DEF:`"$root\sanctum2\dinput8.def`""

if ($Test) {
    Invoke-Cl "`"$root\tests\fake_game.cpp`" /Fe:fake_game.exe"
    Remove-Item "$root\build\sanctum_ap.log" -ErrorAction SilentlyContinue
    & "$root\build\fake_game.exe"
    if ($LASTEXITCODE) { throw 'Fake game failed.' }
    $log = Get-Content "$root\build\sanctum_ap.log" -Raw
    Write-Output $log
    if ($log -notmatch '\[SanctumPlayerController in Mine\]') { throw 'Probe did not report the fake map.' }
    $events = [regex]::Matches($log, 'EVENT [^\r\n]+') | ForEach-Object Value
    $expected = 'EVENT wave-cleared map=Mine wave=1 difficulty=2',
                'EVENT wave-cleared map=Mine wave=2 difficulty=2',
                'EVENT wave-cleared map=Mine wave=3 difficulty=2',
                'EVENT map-complete map=Mine difficulty=2'
    if (($events -join '|') -cne ($expected -join '|')) { throw 'Unexpected events.' }
    & "$root\build\fake_game.exe" --bridge
    if ($LASTEXITCODE) { throw 'Bridge fake game failed.' }
    $bridgeLog = Get-Content "$root\build\sanctum_ap.log" -Raw
    if ($bridgeLog -notmatch 'Activated AP session' -or
        ([regex]::Matches($bridgeLog, 'AP filler: money=100 health=-3').Count -ne 1)) {
        throw 'Missing or replayed filler grant.'
    }
    & "$root\build\fake_game.exe" --invalid-ledger
    if ($LASTEXITCODE) { throw 'Invalid-ledger fake game failed.' }
    $invalidLog = Get-Content "$root\build\sanctum_ap.log" -Raw
    if ($invalidLog -notmatch 'invalid filler ledger; bridge disabled' -or $invalidLog -match 'AP filler:') {
        throw 'Invalid filler ledger did not fail closed.'
    }
    'PASS'
}
