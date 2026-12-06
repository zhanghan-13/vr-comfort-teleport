param([string]$Device = $env:QUEST_SERIAL)
$adbCmd = Get-Command adb -ErrorAction SilentlyContinue
$adb = if ($adbCmd) { $adbCmd.Source } elseif ($env:ANDROID_HOME -and (Test-Path "$env:ANDROID_HOME\platform-tools\adb.exe")) { "$env:ANDROID_HOME\platform-tools\adb.exe" } else { Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe" }
$adbPrefix = if ($Device) { @("-s", $Device) } else { @() }
Write-Host "Streaming ComfortBatman & ComfortWrath2 logs from Quest 3 (Ctrl+C to stop)..."
& $adb @adbPrefix logcat -v time ComfortBatman:I ComfortWrath2:I AndroidRuntime:E DEBUG:I "*:S"
