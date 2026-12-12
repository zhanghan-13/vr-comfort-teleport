param(
    [ValidateSet("wrath2", "batman")][string]$Game = "wrath2",
    [ValidateSet("startup", "status", "roundtrip", "edgesuite", "all", "probe", "tptest", "snaptest", "drawtest")]
    [string]$Cmd = "status",
    [string]$Device = $env:QUEST_SERIAL,
    [switch]$Launch,
    [switch]$OpenModPrompt,
    [switch]$Screenshot,
    [ValidateRange(2, 300)][int]$TimeoutSeconds = 30
)
$ErrorActionPreference = 'Stop'
$adbCmd = Get-Command adb -ErrorAction SilentlyContinue
$adb = if ($adbCmd) { $adbCmd.Source } elseif ($env:ANDROID_HOME -and (Test-Path "$env:ANDROID_HOME\platform-tools\adb.exe")) { "$env:ANDROID_HOME\platform-tools\adb.exe" } else { Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe" }
$adbPrefix = @(if ($Device) { "-s"; $Device })
$pkg = if ($Game -eq "wrath2") { "com.Sanzaru.Wrath2" } else { "com.camouflaj.manta" }
$dir = "/sdcard/Android/data/$pkg/files"
$inbox = "$dir/comfort_test_inbox.txt"
$resultFile = "$dir/comfort_test_result.txt"
$Cmd = $Cmd.ToLowerInvariant()
if ($Game -eq 'wrath2' -and $Cmd -in 'probe','tptest','snaptest') { throw "$Cmd only works with Batman" }
# Batman v1.3 silently ignores 'edgesuite'. Both games understand 'all'.
if ($Cmd -eq 'edgesuite') { $Cmd = 'all' }

function Invoke-DeviceShell([string]$Command) {
    $out = & $adb @adbPrefix shell $Command
    if ($LASTEXITCODE -ne 0) { throw "ADB failed. Check device, authorization and file access: $Command" }
    return ($out -join [Environment]::NewLine).Trim()
}

function Get-QuestForeground {
    Invoke-DeviceShell "dumpsys activity activities | grep -E '^[ ]*ResumedActivity:|topResumedActivity=.*com.oculus.guardian/' || true"
}

function Open-QuestModDialog([string]$Foreground) {
    # This is the developer's Open App button only. Never choose Restore,
    # dismiss Guardian, or send an input event to an unrecognized window.
    if ($Foreground -notmatch 'com\.oculus\.vrshell/(?:com\.oculus\.vrshell)?\.systemdialog\.launchcheck\.UnOfficialAppDialogActivity\b') {
        return $false
    }
    $file = "/data/local/tmp/ct-$([guid]::NewGuid().ToString('N')).xml"
    try {
        # Preserve non-ASCII text when adb runs under Windows PowerShell 5.1.
        $encoded = Invoke-DeviceShell "uiautomator dump --compressed $file >/dev/null && base64 $file"
        [xml]$ui = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($encoded))
    } finally { $null = Invoke-DeviceShell "rm -f $file" }
    $body = $ui.SelectSingleNode("//node[@resource-id='com.oculus.vrshell:id/oc_dialog_body_text']")
    # The Chinese dialog has no spaces around the English title.
    $gameTitle = if ($Game -eq 'batman') { '(?<![a-z0-9])Batman:\s*Arkham Shadow(?![a-z0-9])' } else { '(?<![a-z0-9])Asgard[''\u2019]s Wrath (?:2|II)(?![a-z0-9])' }
    $buttons = $ui.SelectNodes("//node[@package='com.oculus.vrshell' and @resource-id='com.oculus.vrshell:id/oc_dialog_secondary_button' and @enabled='true' and @clickable='true']")
    if (!$body -or $body.text -notmatch $gameTitle -or $buttons.Count -ne 1 -or
        $buttons[0].text -notmatch '^(Open App|\u6253\u5F00\u5E94\u7528)$' -or
        $buttons[0].bounds -notmatch '^\[(\d+),(\d+)\]\[(\d+),(\d+)\]$') {
        throw "Cannot verify the Open App button for $pkg. No tap sent."
    }
    $left, $upper, $right, $lower = [int]$Matches[1], [int]$Matches[2], [int]$Matches[3], [int]$Matches[4]
    if ($left -ge $right -or $upper -ge $lower -or (Get-QuestForeground) -ne $Foreground) {
        throw 'Invalid bounds or changed foreground. No tap sent.'
    }
    $x = [int](($left + $right) / 2)
    $y = [int](($upper + $lower) / 2)
    $null = Invoke-DeviceShell "input -d 0 tap $x $y"
    # ADB also returns success when the sleeping headset ignores a tap.
    # Never retry a coordinate after the dialog or activity has changed.
    for ($poll = 0; $poll -lt 8; $poll++) {
        Start-Sleep -Milliseconds 250
        $after = Get-QuestForeground
        Assert-QuestReady $after
        if ($after -and $after -notmatch 'UnOfficialAppDialogActivity') {
            Write-Host "Open App dialog closed for $pkg. Waiting for the game."
            return $true
        }
    }
    throw "Open App dialog for $pkg did not close after one tap. No further input sent."
}

function Assert-QuestReady([string]$Foreground) {
    if ($Foreground -match 'com\.oculus\.guardian/.*GuardianDialogActivity') {
        throw 'Quest Guardian is active. Check tracking and boundary status. No boundary settings changed.'
    }
}

function Assert-RoundTripFocus {
    $front = Get-QuestForeground
    Assert-QuestReady $front
    if (!$front.Contains("$pkg/") -or $gamePid -notmatch '^\d+$' -or
        (Invoke-DeviceShell $pidCommand) -ne $gamePid) {
        throw 'Game not in foreground or process changed. No movement test sent.'
    }
    $event = Invoke-DeviceShell "logcat -d --pid=$gamePid -s OpenXR_SessionImpl | grep PostSessionStateChange | tail -1"
    if ($event -notmatch '-> XR_SESSION_STATE_FOCUSED\s*\z') {
        throw 'No confirmed OpenXR focus. No movement test sent.'
    }
}

function Test-RoundTripResult([string]$Text, [string]$Ticket) {
    # Independently check the four game samples. A success string alone
    # cannot establish that the player reached either end of the trip.
    $number = '-?[0-9]+(?:\.[0-9]+)?'
    $point = "\(($number),($number),($number)\)"
    $pattern = "(?m)^\[ROUNDTRIP\] id=$Ticket from=$point target=$point landed=$point back=$point " +
               "moved=($number)m errTarget=($number)m errReturn=($number)m => PASS\z"
    if ([regex]::Matches($Text,'\[ROUNDTRIP\] id=').Count -ne 1 -or $Text -notmatch $pattern) { return $false }
    $sample = $Matches
    function Get-SampleDistance([int]$Start, [int]$End) {
        $sum = 0.0
        for ($i = 0; $i -lt 3; $i++) {
            $delta = [double]$sample[($Start + $i)] - [double]$sample[($End + $i)]
            $sum += $delta * $delta
        }
        return [Math]::Sqrt($sum)
    }
    $range = Get-SampleDistance 1 4
    $moved = Get-SampleDistance 1 7
    $targetError = Get-SampleDistance 4 7
    $returnError = Get-SampleDistance 1 10
    # Samples have millimetre precision. Allow for rounding in all three axes.
    return ($range -ge 0.648 -and $range -le 1.352 -and
            [Math]::Abs([double]$sample[2] - [double]$sample[5]) -le 0.082 -and
            $moved -ge 0.398 -and $targetError -le 0.202 -and $returnError -le 0.152 -and
            [Math]::Abs($moved - [double]$sample[13]) -lt 0.003 -and
            [Math]::Abs($targetError - [double]$sample[14]) -lt 0.003 -and
            [Math]::Abs($returnError - [double]$sample[15]) -lt 0.003)
}

$pidCommand = "pidof $pkg || true"
if ($OpenModPrompt) { $null = Invoke-DeviceShell "input keyevent KEYCODE_WAKEUP; sleep 0.5" }
if (!(Invoke-DeviceShell $pidCommand)) {
    if (!$Launch) { throw "$pkg is not running. Use -Launch to start the installed game." }
    Assert-QuestReady (Get-QuestForeground)
    # Both activities lack CATEGORY_DEFAULT. A package-only am start may
    # fail even when cmd package resolve-activity reports a match.
    $activity = if ($Game -eq 'wrath2') { 'com.epicgames.ue4.GameActivity' } else { 'com.unity3d.player.UnityPlayerActivity' }
    $start = Invoke-DeviceShell "am start -a android.intent.action.MAIN -c com.oculus.intent.category.VR -n $pkg/$activity 2>&1"
    if ($start -match '(?m)^Error|Exception|unable to resolve') { throw $start }
    Write-Host $start
}
$promptOpened = $false
$observedPid = ''
$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
$hooksReady = $false
$xrState = 'unknown'
do {
    $gamePid = Invoke-DeviceShell $pidCommand
    if ($Cmd -eq 'startup' -or ($OpenModPrompt -and !$promptOpened)) {
        $focus = Get-QuestForeground
        Assert-QuestReady $focus
        if ($OpenModPrompt -and !$promptOpened) { $promptOpened = Open-QuestModDialog $focus }
    }
    if ($Cmd -eq 'startup') {
        # The app can render before a playable pawn exists. Keep startup
        # observations separate from status and movement test results.
        if ($gamePid -match '^\d+$') {
            if ($observedPid -ne $gamePid) {
                $observedPid = $gamePid
                $hooksReady = $false
                $xrState = 'unknown'
            }
            $events = Invoke-DeviceShell "logcat -d --pid=$gamePid -s ComfortBatman ComfortWrath2 OpenXR_SessionImpl | grep -E 'hooks installed:|Hooks installed:|PostSessionStateChange:' || true"
            $pattern = if ($Game -eq 'batman') {
                'ComfortBatman.*Hooks installed: InputMovementUpdate=1\b.*TurnApply=1\b.*SmoothTurnBlock=1\b'
            } else { 'ComfortWrath2.*hooks installed: HandleInput=1\b.*AddTraversalInput=1\b' }
            if ($events -match $pattern) { $hooksReady = $true }
            $transitions = [regex]::Matches($events, '-> XR_SESSION_STATE_(\w+)')
            if ($transitions.Count) { $xrState = $transitions[$transitions.Count - 1].Groups[1].Value }
            if ($hooksReady -and $xrState -eq 'FOCUSED' -and $focus.Contains("$pkg/") -and
                (Invoke-DeviceShell $pidCommand) -eq $gamePid) {
                Write-Output "[STARTUP] $pkg pid=$gamePid hooks=OK OpenXR=$xrState. Gameplay not tested."
                return
            }
        }
        if ((Get-Date) -ge $deadline) { throw "Startup incomplete for $pkg. Hooks ready=$hooksReady OpenXR=$xrState. Check tracking and launch dialogs." }
        Start-Sleep -Milliseconds 500
        continue
    }
    if ($gamePid -and (Invoke-DeviceShell "[ -f '$inbox' ] && echo ready || echo waiting") -eq 'ready') { break }
    if ((Get-Date) -ge $deadline) { throw 'Game or mod not ready. Check for launch prompts and verify that the mod is loaded.' }
    Start-Sleep -Milliseconds 500
} while ($true)

function Save-QuestScreenshot {
    $file = "/data/local/tmp/ct-$([guid]::NewGuid().ToString('N')).png"
    try {
        $null = Invoke-DeviceShell "screencap -p $file"
        & $adb @adbPrefix pull $file (Join-Path $PSScriptRoot "last_$($Game)_test.png") | Out-Null
        if ($LASTEXITCODE) { throw 'Screenshot transfer failed' }
    } finally { $null = Invoke-DeviceShell "rm -f $file" }
}

function Invoke-LiveCommand([string]$Name) {
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    $retryAfter = (Get-Date).AddSeconds(1)
    $retried = $false
    $isTrip = $Name -match '^roundtrip-([1-9][0-9]{0,17})$'
    if ($isTrip) {
        $ticket = $Matches[1]
        Assert-RoundTripFocus
    }
    # Keep the app-owned files in place. Never accept stale results or overwrite a queued command.
    $null = Invoke-DeviceShell "[ ! -s '$inbox' ] && { [ ! -f '$resultFile' ] || : > '$resultFile'; } && printf '%s\n' '$Name' > '$inbox'"
    $shotTaken = $false
    try {
        do {
            Start-Sleep -Milliseconds 300
            $result = Invoke-DeviceShell "if [ ! -s '$inbox' ] && [ -s '$resultFile' ]; then cat '$resultFile'; fi"
            if (!$result -and $Name -eq 'status' -and $OpenModPrompt -and !$promptOpened) {
                $focus = Get-QuestForeground
                Assert-QuestReady $focus
                $promptOpened = Open-QuestModDialog $focus
            }
            if (!$result) {
                # An old empty inbox can outlive its process. The mod truncates
                # it during init. Retry only the read-only status, never a move.
                if ($Name -eq 'status' -and $Launch -and !$retried -and
                    (Get-Date) -ge $retryAfter) {
                    if ((Invoke-DeviceShell $pidCommand) -ne $gamePid) { throw 'Game exited or restarted while waiting for status' }
                    $retry = Invoke-DeviceShell "if [ -f '$inbox' ] && [ ! -s '$inbox' ] && [ ! -s '$resultFile' ]; then printf '%s\n' 'status' > '$inbox' && echo sent; fi"
                    $retried = $retry -eq 'sent'
                    $retryAfter = (Get-Date).AddSeconds(1)
                }
                continue
            }
            if ($result -match '\[ABORTED\]|\[SKIPPED\] need') { throw $result }
            if ($isTrip) {
                if ($result -match '\[ROUNDTRIP\] id=') {
                    if (!(Test-RoundTripResult $result $ticket) -or
                        $result -match '=> FAIL' -or (Invoke-DeviceShell $pidCommand) -ne $gamePid) {
                        throw "Roundtrip not verified. Check player position. $result"
                    }
                    return $result
                }
                continue
            }
            if ($Screenshot -and !$shotTaken -and $result -match '\[DRAWTEST\] started|RESTORE exact origin') {
                $shotTaken = $true
                Save-QuestScreenshot
            }
            $complete = switch ($Name) {
                'status'   { $result -match '\[STATUS\]' }
                'probe'    { $result -match '\[PROBE_SUMMARY\]' }
                'snaptest' { $result -match '\[SNAPTEST\]' }
                'tptest'   { $result -match '\[TPTEST\] (moved|SKIPPED)' }
                'drawtest' { $result -match '\[DRAWTEST\].*=>|E12 ' }
                'all' {
                    if ($Game -eq 'batman') {
                        $result -match '\[DRAWTEST\].*=>' -and $result -match '\[SNAPTEST\]' -and
                            $result -match '\[PROBE_SUMMARY\]' -and $result -match '\[TPTEST\] (moved|SKIPPED)'
                    } else { $result -match 'EDGESUITE SUMMARY' -and $result -match '\[(PASS|FAIL)\] E12 ' }
                }
            }
            if ($complete) {
                if ((Invoke-DeviceShell $pidCommand) -ne $gamePid) { throw 'Game process changed during test' }
                if ($result -match '\[FAIL\]|=> (FAIL|CHECK)|[1-9]\d* failed|\[TPTEST\] SKIPPED') { throw $result }
                return $result
            }
        } while ((Get-Date) -lt $deadline)
        $focus = Get-QuestForeground
        Assert-QuestReady $focus
        if ($focus -match 'UnOfficialAppDialogActivity') { throw "Quest is waiting for Open App. Use -OpenModPrompt to select it for $pkg." }
        if ($Name -eq 'status' -and $gamePid -match '^\d+$') {
            $events = Invoke-DeviceShell "logcat -d --pid=$gamePid -s ComfortBatman ComfortWrath2 OpenXR_SessionImpl | grep -E 'Input callback entered|SELFTEST|PostSessionStateChange:' || true"
            $callback = $events -match 'Input callback entered'
            $pawn = $events -match 'SELFTEST'
            $xr = ($events -split '\r?\n' | Where-Object { $_ -match 'PostSessionStateChange:' } | Select-Object -Last 1) -replace '^.*-> ',''
            throw "No gameplay status. Observed input callback=$callback player self-test=$pawn OpenXR=$xr. No movement test sent."
        }
        if ($isTrip) { throw "Roundtrip incomplete. Check player position. Last response: $result" }
        throw "Incomplete $Name result. The app may be paused or outside gameplay. Last response: $result"
    } finally {
        $null = Invoke-DeviceShell "if [ -s '$inbox' ] && grep -qx '$Name' '$inbox'; then : > '$inbox'; fi"
    }
}

$status = Invoke-LiveCommand 'status'
Write-Output $status
if ($Cmd -eq 'roundtrip') {
    if ($status -notmatch '\ballowed=1\b' -or $status -notmatch '\brt=([1-9][0-9]{0,17})\b') {
        throw 'No fresh roundtrip ticket. Requires updated mod, normal teleport, idle stick and active on-foot gameplay. No movement test sent.'
    }
    $ticket = $Matches[1]
    Invoke-LiveCommand "roundtrip-$ticket"
    return
}
if ($Cmd -ne 'status') {
    if ($Cmd -in 'all','tptest','snaptest' -and $status -notmatch '\ballowed=1\b') {
        throw 'Gameplay is locked. No movement test sent.'
    }
    if ($Cmd -eq 'all' -and $Game -eq 'wrath2' -and $status -notmatch '\bmoveMode=1\b') {
        throw 'Move to ordinary ground before running the suite.'
    }
    Invoke-LiveCommand $Cmd
}
