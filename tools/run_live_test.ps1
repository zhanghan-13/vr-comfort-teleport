param(
    [ValidateSet("wrath2", "batman")]
    [string]$Game = "wrath2",
    [string]$Cmd = "edgesuite",
    [string]$Device = $env:QUEST_SERIAL
)

$adbCmd = Get-Command adb -ErrorAction SilentlyContinue
$adb = if ($adbCmd) { $adbCmd.Source } elseif ($env:ANDROID_HOME -and (Test-Path "$env:ANDROID_HOME\platform-tools\adb.exe")) { "$env:ANDROID_HOME\platform-tools\adb.exe" } else { Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe" }
$adbPrefix = if ($Device) { @("-s", $Device) } else { @() }
$pkg = if ($Game -eq "wrath2") { "com.Sanzaru.Wrath2" } else { "com.camouflaj.manta" }
$dir = "/sdcard/Android/data/$pkg/files"

Write-Host "=== Checking $pkg ==="
$gamePid = & $adb @adbPrefix shell "pidof $pkg"
Write-Host "PID: $gamePid"
if (-not $gamePid) {
    Write-Warning "$pkg is not running yet. Open it on Quest 3 and enter a playable scene first."
    exit 1
}

Write-Host "Sending live test command '$Cmd'..."
# v1.3 pre-creates app-owned comfort_test_inbox.txt (zero Android 14 FUSE EACCES)
& $adb @adbPrefix shell "if [ -f $dir/comfort_test_inbox.txt ]; then printf '%s\n' '$Cmd' > $dir/comfort_test_inbox.txt; elif [ -f $dir/comfort_test_result.txt ]; then printf '%s\n' '$Cmd' > $dir/comfort_test_result.txt && mv $dir/comfort_test_result.txt $dir/comfort_test_cmd.txt; else printf '%s\n' '$Cmd' > $dir/comfort_test_cmd.txt; fi"
Start-Sleep -Seconds 2

$shot = Join-Path $PSScriptRoot "last_${Game}_test.png"
& $adb @adbPrefix shell "screencap -p /data/local/tmp/comfort_shot.png"
& $adb @adbPrefix pull /data/local/tmp/comfort_shot.png $shot | Out-Null
& $adb @adbPrefix shell "rm -f /data/local/tmp/comfort_shot.png"
Write-Host "Saved stereo screenshot: $shot"

Start-Sleep -Seconds 3
Write-Host "`n=== LIVE TEST RESULT ==="
& $adb @adbPrefix shell "cat $dir/comfort_test_result.txt 2>&1"
Write-Host "`n=== RECENT MOD LOG ==="
& $adb @adbPrefix shell "tail -n 25 $dir/comfort_teleport.log 2>&1"
