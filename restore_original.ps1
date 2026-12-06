param(
    [ValidateSet("all", "batman", "wrath2")]
    [string]$Game = "all",
    [string]$Device = $env:QUEST_SERIAL
)
$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$swap = Join-Path $root "tools\quest_apk_swap.ps1"

if ($Game -eq "all" -or $Game -eq "batman") {
    $orig = Join-Path $root "backups\original-apks\com.camouflaj.manta.base.apk"
    Write-Host "Restoring original Batman: Arkham Shadow APK..."
    & $swap -Package com.camouflaj.manta -ApkPath $orig -BackupApkPath $orig -Device $Device
}
if ($Game -eq "all" -or $Game -eq "wrath2") {
    $orig = Join-Path $root "backups\original-apks\com.Sanzaru.Wrath2.base.apk"
    Write-Host "Restoring original Asgard's Wrath 2 APK..."
    & $swap -Package com.Sanzaru.Wrath2 -ApkPath $orig -BackupApkPath $orig -Device $Device
}
Write-Host "Restore complete."
