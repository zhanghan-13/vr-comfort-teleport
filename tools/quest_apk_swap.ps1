param(
    [Parameter(Mandatory=$true)][string]$Package,
    [Parameter(Mandatory=$true)][string]$ApkPath,
    [Parameter(Mandatory=$true)][string]$BackupApkPath,
    [string]$Device = $env:QUEST_SERIAL
)
$ErrorActionPreference = "Stop"
$adbCmd = Get-Command adb -ErrorAction SilentlyContinue
$adb = if ($adbCmd) { $adbCmd.Source } elseif ($env:ANDROID_HOME -and (Test-Path "$env:ANDROID_HOME\platform-tools\adb.exe")) { "$env:ANDROID_HOME\platform-tools\adb.exe" } else { Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe" }
$adbPrefix = if ($Device) { @("-s", $Device) } else { @() }

function Adb-Run {
    param([string[]]$AdbArgs)
    $out = & $adb @adbPrefix @AdbArgs 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw "adb $($AdbArgs -join ' ') failed ($LASTEXITCODE): $out"
    }
    return $out
}

if (!(Test-Path -LiteralPath $ApkPath)) { throw "APK not found: $ApkPath" }
if (!(Test-Path -LiteralPath $BackupApkPath)) { throw "Backup APK not found: $BackupApkPath" }

# Force-stop app first
& $adb @adbPrefix shell am force-stop $Package | Out-Null

# Check if OBB and data exist
$obb = "/sdcard/Android/obb/$Package"
$obbBak = "/sdcard/Android/obb/$Package.comfortbak"
$dat = "/sdcard/Android/data/$Package"
$datBak = "/sdcard/Android/data/$Package.comfortbak"

$hasObb = (& $adb @adbPrefix shell "[ -d '$obb' ] && echo YES || echo NO").Trim() -eq "YES"
$hasDat = (& $adb @adbPrefix shell "[ -d '$dat' ] && echo YES || echo NO").Trim() -eq "YES"
$hasObbBak = (& $adb @adbPrefix shell "[ -d '$obbBak' ] && echo YES || echo NO").Trim() -eq "YES"
$hasDatBak = (& $adb @adbPrefix shell "[ -d '$datBak' ] && echo YES || echo NO").Trim() -eq "YES"

if ($hasObbBak -or $hasDatBak) {
    throw "Existing .comfortbak folder found on device! Inspect before proceeding to avoid overwriting backup."
}

Write-Host "Preserving OBB ($hasObb) and external data ($hasDat) for $Package..."
if ($hasObb) {
    Adb-Run @("shell", "mv", $obb, $obbBak) | Out-Null
    $verify = (& $adb @adbPrefix shell "[ -d '$obbBak' ] && [ ! -d '$obb' ] && echo OK || echo FAIL").Trim()
    if ($verify -ne "OK") { throw "Failed to safely move OBB aside! Aborting before uninstall." }
}
if ($hasDat) {
    Adb-Run @("shell", "mv", $dat, $datBak) | Out-Null
    $verify = (& $adb @adbPrefix shell "[ -d '$datBak' ] && [ ! -d '$dat' ] && echo OK || echo FAIL").Trim()
    if ($verify -ne "OK") {
        if ($hasObb) { & $adb @adbPrefix shell mv $obbBak $obb | Out-Null }
        throw "Failed to safely move data aside! Rolled back OBB and aborting before uninstall."
    }
}

$installedOk = $false
try {
    Write-Host "Uninstalling existing $Package (OBB & data safely preserved)..."
    $pkgExists = (& $adb @adbPrefix shell pm path $Package 2>&1) -match "package:"
    if ($pkgExists) {
        Adb-Run @("uninstall", $Package) | Out-Null
    }
    Write-Host "Installing $ApkPath..."
    Adb-Run @("install", "-g", $ApkPath) | Out-Null
    $installedOk = $true
}
finally {
    if (!$installedOk) {
        Write-Warning "Install failed! Attempting automatic rollback to original APK..."
        & $adb @adbPrefix install -g $BackupApkPath | Out-Null
    }
    # Clean any empty auto-created dirs and restore preserved OBB & data
    if ($hasObb) {
        & $adb @adbPrefix shell "rm -rf '$obb' && mv '$obbBak' '$obb'" | Out-Null
        $okObb = (& $adb @adbPrefix shell "[ -d '$obb' ] && echo OK || echo FAIL").Trim()
        Write-Host "OBB restored: $okObb"
    }
    if ($hasDat) {
        & $adb @adbPrefix shell "rm -rf '$dat' && mv '$datBak' '$dat'" | Out-Null
        $okDat = (& $adb @adbPrefix shell "[ -d '$dat' ] && echo OK || echo FAIL").Trim()
        Write-Host "External data restored: $okDat"
    }
    if ($installedOk -and $hasObb) {
        Write-Host "Refreshing Android 14 OBB UID ownership via in-place reinstall..."
        & $adb @adbPrefix install -r -g $ApkPath | Out-Null
    }
}
Write-Host "Swap complete for $Package (installedOk=$installedOk)"
