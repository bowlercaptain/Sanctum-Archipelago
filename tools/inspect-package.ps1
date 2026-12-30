param([string]$Package, [string]$Library)
$ErrorActionPreference = 'Stop'
[Reflection.Assembly]::LoadFrom($Library) | Out-Null
$p = [UELib.UnrealLoader]::LoadFullPackage($Package, [IO.FileAccess]::Read)
foreach ($o in $p.Objects) {
    if ($null -ne $o.ExportTable -and "$($o.Class.Name)" -match 'SanctumWaveSpawner|SanctumMapInfo') {
        Write-Output "OBJECT $($o.Name) CLASS $($o.Class.Name)"
        Write-Output $o.Decompile()
    }
}
