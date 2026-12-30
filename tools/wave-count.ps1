param([string]$Package, [string]$Library)
$ErrorActionPreference = 'Stop'
[Reflection.Assembly]::LoadFrom($Library) | Out-Null
$p = [UELib.UnrealLoader]::LoadFullPackage($Package, [IO.FileAccess]::Read)
foreach ($o in $p.Objects) {
    if ($null -eq $o.ExportTable -or "$($o.Class.Name)" -notmatch '^SanctumWaveSpawner(?!Endless)') { continue }
    $b = $o.CopyBuffer()
    $waveName = ($p.Names | Where-Object Name -eq 'mWaves' | Select-Object -First 1).Index
    $arrayName = ($p.Names | Where-Object Name -eq 'ArrayProperty' | Select-Object -First 1).Index
    for ($at = 4; $at + 28 -le $b.Length; $at += 4) {
        if ([BitConverter]::ToInt32($b, $at) -eq $waveName -and
            [BitConverter]::ToInt32($b, $at + 8) -eq $arrayName -and
            [BitConverter]::ToInt32($b, $at + 16) -gt 4) {
            "WAVES $([IO.Path]::GetFileNameWithoutExtension($Package)) $($o.Name) $([BitConverter]::ToInt32($b, $at + 24))"
            break
        }
    }
}
