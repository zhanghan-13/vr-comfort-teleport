param(
    [ValidateSet("all", "batman", "wrath2")]
    [string]$Game = "all",
    [string]$Device = $env:QUEST_SERIAL
)
$ErrorActionPreference = "Stop"
$scriptDir = $PSScriptRoot
$root = Split-Path $scriptDir -Parent
$swap = Join-Path $scriptDir "quest_apk_swap.ps1"

function Find-BackupApk([string]$pkg) {
    foreach ($p in @(
        (Join-Path $scriptDir "backups\$pkg.base.apk"),
        (Join-Path $root "backups\original-apks\$pkg.base.apk")
    )) {
        if (Test-Path -LiteralPath $p) { return $p }
    }
    throw "Original backup APK for $pkg not found in backups."
}

if ($Game -eq "all" -or $Game -eq "batman") {
    $orig = Find-BackupApk "com.camouflaj.manta"
    Write-Host "Restoring original Batman: Arkham Shadow APK..."
    & $swap -Package com.camouflaj.manta -ApkPath $orig -BackupApkPath $orig -Device $Device
}
if ($Game -eq "all" -or $Game -eq "wrath2") {
    $orig = Find-BackupApk "com.Sanzaru.Wrath2"
    Write-Host "Restoring original Asgard's Wrath 2 APK..."
    & $swap -Package com.Sanzaru.Wrath2 -ApkPath $orig -BackupApkPath $orig -Device $Device
}
Write-Host "Restore complete."
