param(
    [Parameter(Mandatory=$true)][ValidateSet("com.Sanzaru.Wrath2", "com.camouflaj.manta")][string]$Package,
    [Parameter(Mandatory=$true)][string]$ApkPath,
    [Parameter(Mandatory=$true)][string]$BackupApkPath,
    [string]$Device = $env:QUEST_SERIAL
)
$ErrorActionPreference = "Stop"
$adbCmd = Get-Command adb -ErrorAction SilentlyContinue
$adb = if ($adbCmd) { $adbCmd.Source } elseif ($env:ANDROID_HOME -and (Test-Path "$env:ANDROID_HOME\platform-tools\adb.exe")) { "$env:ANDROID_HOME\platform-tools\adb.exe" } else { Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe" }
$adbPrefix = @(if ($Device) { "-s"; $Device })

function Invoke-QuestAdb([string[]]$AdbArgs) {
    $out = & $adb @adbPrefix @AdbArgs 2>&1
    if ($LASTEXITCODE -ne 0) { throw "adb $($AdbArgs -join ' ') failed ($LASTEXITCODE): $out" }
    return ($out -join [Environment]::NewLine).Trim()
}

function Test-QuestDirectory([string]$Path) {
    $answer = Invoke-QuestAdb @('shell', "if [ -d '$Path' ]; then echo YES; else echo NO; fi")
    if ($answer -notin 'YES','NO') { throw "Could not check $Path" }
    return $answer -eq 'YES'
}

function Move-QuestDirectory([string]$From, [string]$To) {
    $null = Invoke-QuestAdb @('shell', "[ ! -e '$To' ] && mv '$From' '$To' && [ -d '$To' ] && [ ! -e '$From' ]")
}

foreach ($file in @($ApkPath, $BackupApkPath)) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "APK not found: $file" }
}
$paths = @("/sdcard/Android/obb/$Package", "/sdcard/Android/data/$Package")
foreach ($path in $paths) {
    if (Test-QuestDirectory "$path.comfortbak") { throw "Existing backup: $path.comfortbak. Inspect before retrying." }
}
$installed = Invoke-QuestAdb @('shell','pm','path',$Package)
if ($installed -notmatch '^package:' -or ($installed -split '\n').Count -ne 1) {
    throw "Expected exactly one installed APK for $Package. Split packages are unsupported."
}

# Same signing key: replace in place. A connection error, full disk, invalid
# package or a downgrade must never trigger an uninstall.
try {
    $null = Invoke-QuestAdb @('install','-r','-g',$ApkPath)
    Write-Host "Updated $Package in place."
    return
} catch {
    if ($_.Exception.Message -notmatch 'INSTALL_FAILED_UPDATE_INCOMPATIBLE.*signature') { throw }
}

Write-Warning "Signing key changed. Uninstall can erase private app storage. Only external data and OBB can be moved aside."
$null = Invoke-QuestAdb @('shell','am','force-stop',$Package)
$pending = @()
$uninstalled = $false
$installedApk = $null
$obbRestored = $false
$errors = @()
try {
    foreach ($path in $paths) {
        if (Test-QuestDirectory $path) {
            # Register first: a failed verification can still mean mv succeeded.
            $pending += $path
            Move-QuestDirectory $path "$path.comfortbak"
        }
    }
    $null = Invoke-QuestAdb @('uninstall',$Package)
    $uninstalled = $true
    $null = Invoke-QuestAdb @('install','-g',$ApkPath)
    $installedApk = $ApkPath
} catch {
    $errors += $_.Exception.Message
} finally {
    if ($uninstalled -and !$installedApk) {
        try {
            $null = Invoke-QuestAdb @('install','-g',$BackupApkPath)
            $installedApk = $BackupApkPath
            Write-Warning "Reinstalled the backup APK."
        } catch { $errors += "APK rollback failed: $_" }
    }
    # Restore each path independently, even after a partial backup or failed rollback.
    foreach ($path in $pending) {
        try {
            $bak = "$path.comfortbak"
            if (!(Test-QuestDirectory $bak)) {
                if (Test-QuestDirectory $path) { continue }
                throw "Both original and backup are missing"
            }
            if (Test-QuestDirectory $path) {
                # The installer can recreate a directory. Never recursively delete it.
                $created = "$path.comfortnew-$([guid]::NewGuid().ToString('N'))"
                Move-QuestDirectory $path $created
                Write-Warning "Kept newly created directory at $created"
            }
            Move-QuestDirectory $bak $path
            if ($path -eq $paths[0]) { $obbRestored = $true }
        } catch { $errors += "Check $path and $path.comfortbak. Restore failed: $_" }
    }
}
if ($installedApk -and $obbRestored) {
    # Refresh Android 14 OBB ownership and propagate a failed refresh.
    try { $null = Invoke-QuestAdb @('install','-r','-g',$installedApk) }
    catch { $errors += "OBB ownership refresh failed: $_" }
}
if ($errors.Count) { throw ($errors -join [Environment]::NewLine) }
Write-Host "Swap complete for $Package"
