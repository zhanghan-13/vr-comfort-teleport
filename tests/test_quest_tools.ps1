# Test only. Replace PATH with a private directory so no real adb can run.
$ErrorActionPreference = 'Stop'
$tools = Join-Path $PSScriptRoot '..\tools'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('comfort-test-' + [guid]::NewGuid().ToString('N'))
$oldPath = $env:Path
$pkg = 'com.camouflaj.manta'
$obb = "/sdcard/Android/obb/$pkg"
$data = "/sdcard/Android/data/$pkg"

function Assert-Simulation([bool]$Condition, [string]$Description) {
    if (!$Condition) { throw "FAIL $Description" }
    Write-Output "PASS $Description"
}

function Invoke-SimulatedDevice {
    $line = $args -join ' '
    $sim.Calls += $line
    $sim.Exit = 0
    if ($line -match '^shell pm path ') { return 'package:/test/base.apk' }
    if ($line -match '^shell am force-stop ') { return }
    if ($line -match "^shell if \[ -d '([^']+)'") {
        if ($sim.Dirs.ContainsKey($Matches[1])) { return 'YES' }
        return 'NO'
    }
    if ($line -match "&& mv '([^']+)' '([^']+)'") {
        $from = $Matches[1]; $to = $Matches[2]
        if ($sim.Scenario -eq 'backup-error' -and $from -eq $data) { $sim.Exit = 1; return 'cannot move data' }
        if ($sim.Scenario -eq 'restore-error' -and $to -eq $obb) { $sim.Exit = 1; return 'cannot restore OBB' }
        if (!$sim.Dirs.ContainsKey($from) -or $sim.Dirs.ContainsKey($to)) { throw "Bad move $line" }
        $sim.Dirs[$to] = $sim.Dirs[$from]
        $sim.Dirs.Remove($from)
        return
    }
    if ($line -match '^uninstall ') {
        if (!$sim.Dirs["$obb.comfortbak"] -or !$sim.Dirs["$data.comfortbak"]) { throw 'Unprotected uninstall' }
        $sim.Uninstalled = $true
        return 'Success'
    }
    if ($line -match '^install -r ' -and !$sim.Uninstalled) {
        if ($sim.Scenario -eq 'same-key') { return 'Success' }
        $sim.Exit = 1
        if ($sim.Scenario -eq 'disk-full') { return 'INSTALL_FAILED_INSUFFICIENT_STORAGE' }
        return 'Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE: signatures do not match]'
    }
    if ($line -match '^install ') {
        if ($line -match 'original.apk') { $sim.RolledBack = $true }
        elseif ($sim.Scenario -eq 'install-error') { $sim.Exit = 1; return 'install failed' }
        if ($line -notmatch ' -r ') { $sim.Dirs[$data] = 'new' }
        return 'Success'
    }
    if ($line -match '^shell pidof ') {
        if ($sim.Scenario -eq 'trip-restart' -and $sim.Command) { return '456' }
        if ($sim.Scenario -like 'launch-*' -and !$sim.Launched) { return }
        return '123'
    }
    if ($line -match '^shell am start ') {
        $sim.Launched = $true
        if ($sim.Scenario -eq 'launch-failed') { return 'Error: Activity not started, unable to resolve Intent' }
        return 'Starting'
    }
    if ($line -eq 'shell input keyevent KEYCODE_WAKEUP; sleep 0.5') { return }
    if ($line -match '^shell dumpsys activity activities') {
        if ($sim.Tapped -and $sim.Scenario -ne 'prompt-stuck') {
            return "ResumedActivity: ActivityRecord{abc u0 $pkg/.GameActivity}"
        }
        if ($sim.Scenario -eq 'trip-guardian') { return 'topResumedActivity=ActivityRecord{x u0 com.oculus.guardian/.GuardianDialogActivity}' }
        if ($sim.Scenario -eq 'trip-wrath2') { return 'ResumedActivity: ActivityRecord{x u0 com.Sanzaru.Wrath2/com.epicgames.ue4.GameActivity}' }
        if ($sim.Scenario -like 'trip-*') { return 'ResumedActivity: ActivityRecord{x u0 com.camouflaj.manta/com.unity3d.player.UnityPlayerActivity}' }
        if ($sim.Scenario -eq 'startup-wrath2') { return 'ResumedActivity: ActivityRecord{abc u0 com.Sanzaru.Wrath2/com.epicgames.ue4.GameActivity}' }
        if ($sim.Scenario -like 'startup-*') { return 'ResumedActivity: ActivityRecord{abc u0 com.camouflaj.manta/com.unity3d.player.UnityPlayerActivity}' }
        if ($sim.Scenario -eq 'guardian') { return 'topResumedActivity=ActivityRecord{abc u0 com.oculus.guardian/.GuardianDialogActivity t42}' }
        if ($sim.Scenario -like 'prompt-*' -and !($sim.Read -and $sim.Scenario -eq 'prompt-changed')) {
            return 'ResumedActivity: ActivityRecord{aaa u0 com.oculus.vrshell/.systemdialog.launchcheck.UnOfficialAppDialogActivity t801}'
        }
        return 'ResumedActivity: ActivityRecord{bbb u0 com.oculus.vrshell/.HomeActivity}'
    }
    if ($line -match '^shell uiautomator dump --compressed ') {
        $sim.Read = $true
        $title = if ($sim.Scenario -in 'prompt-wrath2','prompt-other') { "Asgard's Wrath 2" } else { 'Batman: Arkham Shadow' }
        $label = switch ($sim.Scenario) {
            'prompt-restore' { 'Restore' }
            'prompt-batman' { '&#x6253;&#x5F00;&#x5E94;&#x7528;' }
            default { 'Open App' }
        }
        $xml = @"
<hierarchy>
  <node resource-id="com.oculus.vrshell:id/oc_dialog_body_text" text="&#x7248;&#x672C;$title&#x4E0D;&#x662F;" />
  <node package="com.oculus.vrshell" resource-id="com.oculus.vrshell:id/oc_dialog_primary_button" text="Restore" clickable="true" enabled="true" bounds="[40,389][440,444]" />
  <node package="com.oculus.vrshell" resource-id="com.oculus.vrshell:id/oc_dialog_secondary_button" text="$label" clickable="true" enabled="true" bounds="[40,454][440,510]" />
</hierarchy>
"@
        return [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($xml))
    }
    if ($line -like 'shell rm -f /data/local/tmp/ct-*.xml') { $sim.XmlRemoved = $true; return }
    if ($line -eq 'shell input -d 0 tap 240 482') { $sim.Tapped++; return }
    if ($line -match '^shell logcat -d --pid=123 ') {
        if ($sim.Scenario -eq 'startup-wrath2') {
            'ComfortWrath2: Wrath2 hooks installed: HandleInput=1 (x) AddTraversalInput=1 (x)'
        } elseif ($sim.Scenario -ne 'startup-no-hooks') {
            'ComfortBatman: Hooks installed: InputMovementUpdate=1 (x) TurnApply=1 (x) SmoothTurnBlock=1 (x)'
        }
        'OpenXR_SessionImpl: PostSessionStateChange: XR_SESSION_STATE_VISIBLE -> XR_SESSION_STATE_FOCUSED'
        if ($sim.Scenario -in 'startup-paused','trip-paused') { 'OpenXR_SessionImpl: PostSessionStateChange: XR_SESSION_STATE_FOCUSED -> XR_SESSION_STATE_VISIBLE' }
        return
    }
    if ($line -match 'echo ready') { return 'ready' }
    if ($line -match 'echo sent') { $sim.Retried++; return 'sent' }
    if ($line -match "printf .* '([a-z0-9-]+)' >") {
        $sim.Command = $Matches[1]
        if ($line -notmatch ': > .*comfort_test_result') { throw 'Stale result not cleared' }
        return
    }
    if ($line -match 'grep -qx') { $sim.Cleared = $true; return }
    if ($line -match 'then cat ') {
        if ($sim.Scenario -eq 'launch-stale' -and !$sim.Retried) { return }
        if ($sim.Scenario -eq 'timeout') { return }
        if ($sim.Command -eq 'status') {
            if ($sim.Scenario -like 'trip-*') {
                if ($sim.Scenario -eq 'trip-old-mod') { return '[STATUS] allowed=1' }
                if ($sim.Scenario -eq 'trip-locked') { return '[STATUS] allowed=0 rt=99001234' }
                if ($sim.Scenario -eq 'trip-not-ready') { return '[STATUS] allowed=1 rt=0' }
                return '[STATUS] allowed=1 rt=99001234'
            }
            if ($sim.Scenario -eq 'locked') { return '[STATUS] allowed=0' }
            return '[STATUS] moveMode=1 allowed=1'
        }
        if ($sim.Command -eq 'roundtrip-99001234') {
            $sim.Polls++
            if ($sim.Polls -eq 1) { return '[ROUNDTRIP] outbound sent, waiting for position' }
            if ($sim.Scenario -eq 'trip-interrupt') { return '[ABORTED] gameplay interrupted' }
            if ($sim.Scenario -eq 'trip-incomplete') { return '[ROUNDTRIP] outbound sent, waiting for position' }
            $id = if ($sim.Scenario -eq 'trip-stale') { 89001234 } else { 99001234 }
            $verdict = if ($sim.Scenario -eq 'trip-fail') { 'FAIL' } else { 'PASS' }
            $text = "[ROUNDTRIP] id=$id from=(0,0,0) target=(0,0,1) landed=(0,0,1) back=(0,0,0) moved=1.000m errTarget=0.000m errReturn=0.000m => $verdict"
            switch ($sim.Scenario) {
                'trip-false-pass' { return $text.Replace('landed=(0,0,1)','landed=(0,0,0)') }
                'trip-wrong-return' { return $text.Replace('back=(0,0,0)','back=(0.18,0,0)').Replace('errReturn=0.000','errReturn=0.180') }
                'trip-nan' { return $text.Replace('target=(0,0,1)','target=(0,NaN,1)') }
                'trip-duplicate' { return ($text + [Environment]::NewLine + $text) }
                'trip-unit-error' { return $text.Replace('moved=1.000','moved=100.000') }
                'trip-wrath2' { return $text.Replace('(0,0,0)','(-5.850,3.250,0)').Replace('(0,0,1)','(-5.850,3.250,1)') }
                default { return $text }
            }
        }
        if ($sim.Command -ne 'all') { throw 'Incorrect suite command' }
        if ($sim.Scenario -eq 'wrath2') {
            $sim.Polls++
            if ($sim.Polls -eq 1) { return 'EDGESUITE SUMMARY: 10 passed, 0 failed (awaiting E12 drawtest)' }
            return 'EDGESUITE SUMMARY: 10 passed, 0 failed [PASS] E12 draw'
        }
        $result = '[PROBE_SUMMARY] validDirs=5/8 [SNAPTEST] => PASS [DRAWTEST] => PASS [TPTEST] moved=1.2m => '
        if ($sim.Scenario -eq 'failed-test') { return $result + 'CHECK' }
        return $result + 'PASS'
    }
    throw "Unexpected adb call: $line"
}

try {
    New-Item -ItemType Directory -Path $tmp | Out-Null
    $fake = Join-Path $tmp 'adb.ps1'
    Set-Content -LiteralPath $fake -Value 'Invoke-SimulatedDevice @args; exit $sim.Exit'
    $target = New-Item -Path (Join-Path $tmp 'test.apk') -ItemType File
    $backup = New-Item -Path (Join-Path $tmp 'original.apk') -ItemType File
    $env:Path = $tmp
    if ((Get-Command adb).Source -ne $fake) { throw 'Refusing to test with real adb' }
    foreach ($scenario in 'same-key','disk-full','backup-error','install-error','restore-error','normal') {
        $sim = @{ Scenario=$scenario; Dirs=@{ $obb='obb'; $data='data' }; Calls=@() }
        $reason = ''
        try {
            & "$tools\quest_apk_swap.ps1" -Package $pkg -ApkPath $target.FullName -BackupApkPath $backup.FullName -Device ''
        } catch { $reason = $_.Exception.Message }
        $expectError = $scenario -notin 'same-key','normal'
        $expectUninstall = $scenario -in 'install-error','restore-error','normal'
        $location = if ($scenario -eq 'restore-error') { "$obb.comfortbak" } else { $obb }
        Assert-Simulation ([bool]$reason -eq $expectError -and [bool]$sim.Uninstalled -eq $expectUninstall -and
            $sim.Dirs[$location] -eq 'obb' -and $sim.Dirs[$data] -eq 'data' -and
            [bool]$sim.RolledBack -eq ($scenario -eq 'install-error') -and !($sim.Calls -match 'rm -rf')) "Swap $scenario $reason"
    }
    foreach ($scenario in 'batman','wrath2','locked','failed-test','timeout') {
        $sim = @{ Scenario=$scenario; Calls=@(); Polls=0 }
        $game = if ($scenario -eq 'wrath2') { 'wrath2' } else { 'batman' }
        $reason = ''
        try {
            $null = & "$tools\run_live_test.ps1" -Game $game -Cmd edgesuite -TimeoutSeconds 2 -Device ''
        } catch { $reason = $_.Exception.Message }
        Assert-Simulation ([bool]$reason -eq ($scenario -in 'locked','failed-test','timeout') -and
            $sim.Cleared -and !($sim.Calls -match 'screencap') -and
            ($scenario -ne 'locked' -or $sim.Command -eq 'status') -and
            ($scenario -ne 'wrath2' -or $sim.Polls -eq 2)) "Live $scenario $reason"
    }
    foreach ($game in 'batman','wrath2') {
        $sim = @{ Scenario="launch-$game"; Calls=@() }
        $result = & "$tools\run_live_test.ps1" -Game $game -Launch -TimeoutSeconds 2 -Device ''
        $component = if ($game -eq 'wrath2') { 'com.Sanzaru.Wrath2/com.epicgames.ue4.GameActivity' } else { 'com.camouflaj.manta/com.unity3d.player.UnityPlayerActivity' }
        Assert-Simulation ($sim.Launched -and $result -match '\[STATUS\]' -and $sim.Command -eq 'status' -and
            ($sim.Calls -like "*-c com.oculus.intent.category.VR -n $component *") -and !($sim.Calls -match 'screencap|uninstall|install |input ')) "Launch $game status only"
    }
    foreach ($scenario in 'trip-batman','trip-wrath2','trip-old-mod','trip-locked','trip-not-ready','trip-guardian',
        'trip-paused','trip-restart','trip-interrupt','trip-stale','trip-fail','trip-incomplete',
        'trip-false-pass','trip-wrong-return','trip-nan','trip-duplicate','trip-unit-error') {
        $sim = @{ Scenario=$scenario; Calls=@(); Polls=0 }
        $game = if ($scenario -eq 'trip-wrath2') { 'wrath2' } else { 'batman' }
        $reason = ''
        $result = ''
        try { $result = & "$tools\run_live_test.ps1" -Game $game -Cmd roundtrip -Device '' -TimeoutSeconds 2 }
        catch { $reason = $_.Exception.Message }
        $pass = $scenario -in 'trip-batman','trip-wrath2'
        $moves = @($sim.Calls -match "printf .* 'roundtrip-").Count
        $sent = $scenario -notin 'trip-old-mod','trip-locked','trip-not-ready','trip-guardian','trip-paused','trip-restart'
        Assert-Simulation ($moves -eq [int]$sent -and [bool]$reason -ne $pass -and
            (!$pass -or ($sim.Polls -eq 2 -and ($result -join ' ') -match '=> PASS')) -and
            (!$sent -or $sim.Polls -ge 2) -and $sim.Cleared -and !($sim.Calls -match 'input |screencap')) "Roundtrip $scenario $reason"
    }
    $sim = @{ Scenario='launch-stale'; Calls=@(); Retried=0 }
    $result = & "$tools\run_live_test.ps1" -Game batman -Launch -TimeoutSeconds 4 -Device ''
    Assert-Simulation ($sim.Retried -eq 1 -and $sim.Command -eq 'status' -and $result -match '\[STATUS\]') 'Launch inbox reset during startup'
    foreach ($scenario in 'startup-batman','startup-wrath2','startup-paused','startup-no-hooks') {
        $sim = @{ Scenario=$scenario; Calls=@() }
        $game = if ($scenario -eq 'startup-wrath2') { 'wrath2' } else { 'batman' }
        $reason = ''
        $result = ''
        try { $result = & "$tools\run_live_test.ps1" -Game $game -Cmd startup -TimeoutSeconds 2 -Device '' }
        catch { $reason = $_.Exception.Message }
        $ok = $scenario -in 'startup-batman','startup-wrath2'
        Assert-Simulation (($result -match '\[STARTUP\]') -eq $ok -and
            ($ok -or $reason -match 'Startup incomplete') -and !($sim.Calls -match 'printf|input |screencap')) "Startup $scenario $reason $result"
    }
    foreach ($scenario in 'prompt-batman','prompt-wrath2','prompt-stuck','prompt-restore','prompt-other','prompt-changed','guardian','launch-failed') {
        $sim = @{ Scenario=$scenario; Calls=@(); Tapped=0 }
        $game = if ($scenario -eq 'prompt-wrath2') { 'wrath2' } else { 'batman' }
        $reason = ''
        try {
            $null = & "$tools\run_live_test.ps1" -Game $game -Launch -OpenModPrompt -TimeoutSeconds 2 -Device ''
        } catch { $reason = $_.Exception.Message }
        $open = $scenario -in 'prompt-batman','prompt-wrath2'
        $tap = $open -or $scenario -eq 'prompt-stuck'
        Assert-Simulation ([bool]$reason -ne $open -and $sim.Tapped -eq [int]$tap -and
            @($sim.Calls -match 'input -d').Count -eq [int]$tap -and
            [bool]$sim.XmlRemoved -eq ($scenario -like 'prompt-*') -and
            ($open -or !$sim.Command) -and ($scenario -ne 'guardian' -or $reason -match 'Guardian') -and
            ($scenario -ne 'launch-failed' -or $reason -match 'unable to resolve')) "Prompt $scenario $reason"
    }
} finally {
    $env:Path = $oldPath
    foreach ($name in 'adb.ps1','test.apk','original.apk') {
        $file = Join-Path $tmp $name
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
    if (Test-Path -LiteralPath $tmp) { [IO.Directory]::Delete($tmp) }
}
