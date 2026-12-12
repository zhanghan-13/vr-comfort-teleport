param(
    [Parameter(Mandatory=$true)]
    [ValidateSet("batman", "wrath2")]
    [string]$Game,
    [string]$ModBinDir = "",
    [string]$Device = $env:QUEST_SERIAL
)
$ErrorActionPreference = "Stop"
$scriptDir = $PSScriptRoot
$adbCmd = Get-Command adb -ErrorAction SilentlyContinue
$adb = if ($adbCmd) { $adbCmd.Source } elseif ($env:ANDROID_HOME -and (Test-Path "$env:ANDROID_HOME\platform-tools\adb.exe")) { "$env:ANDROID_HOME\platform-tools\adb.exe" } else { Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe" }
if (!(Test-Path -LiteralPath $adb)) { throw "adb.exe not found. Install Android Platform-Tools or add adb to PATH." }
$adbPrefix = @(if ($Device) { "-s"; $Device })

$meta = if ($Game -eq "batman") {
    @{
        Title      = "Batman: Arkham Shadow"
        Package    = "com.camouflaj.manta"
        ProxyName  = "libmain.so"
        OrigName   = "libmain_orig.so"
        ModName    = "libcomfort_batman.so"
        RepoSubDir = "games\batman-arkham-shadow\build"
    }
} else {
    @{
        Title      = "Asgard's Wrath 2"
        Package    = "com.Sanzaru.Wrath2"
        ProxyName  = "libplaycore.so"
        OrigName   = "libplaycore_orig.so"
        ModName    = "libcomfort_wrath2.so"
        RepoSubDir = "games\asgards-wrath-2\build"
    }
}

# Locate prebuilt .so directory (supports both Release zip layout and git repo layout)
if (-not $ModBinDir) {
    $candidates = @(
        (Join-Path $scriptDir "prebuilt"),
        $scriptDir,
        (Join-Path (Split-Path $scriptDir -Parent) $meta.RepoSubDir)
    )
    foreach ($c in $candidates) {
        if ((Test-Path (Join-Path $c $meta.ProxyName)) -and (Test-Path (Join-Path $c $meta.ModName))) {
            $ModBinDir = $c
            break
        }
    }
}
if (-not $ModBinDir) {
    throw "Prebuilt binaries ($($meta.ProxyName), $($meta.ModName)) not found. Download a Release package or run tools\build_quest.ps1 first."
}

$proxySo = Join-Path $ModBinDir $meta.ProxyName
$modSo   = Join-Path $ModBinDir $meta.ModName
$patchPy = Join-Path $scriptDir "patch_apk.py"
$swapPs1 = Join-Path $scriptDir "quest_apk_swap.ps1"

Write-Host "=== Installing Comfort Teleport for $($meta.Title) ==="
Write-Host "Checking Quest 3 connection and installed package $($meta.Package)..."
$pmPath = @((& $adb @adbPrefix shell pm path $meta.Package 2>&1) | Select-String "^package:")
if ($LASTEXITCODE -ne 0 -or $pmPath.Count -eq 0) {
    throw "$($meta.Package) is not installed on your Quest 3. Please install your owned Store copy first."
}
if ($pmPath.Count -ne 1) { throw "Split APK installations are unsupported. Nothing changed." }
$remoteApk = ($pmPath[0].ToString() -replace "^package:", "").Trim()
$packageInfo = & $adb @adbPrefix shell dumpsys package $meta.Package
if ($LASTEXITCODE -ne 0 -or ($packageInfo -join ' ') -notmatch '\bversionCode=(\d+)\b') {
    throw "Could not check the installed version of $($meta.Package)."
}
$installedVersion = $Matches[1]
if ($Game -eq 'wrath2' -and $installedVersion -ne '5513') {
    throw "Unsupported Wrath 2 build $installedVersion. This mod uses native field offsets from 12.1.1689309 (5513)."
}

# Back up the user's OWN original Store APK (never overwrite an existing original backup!)
$backupDir = Join-Path $scriptDir "backups"
New-Item -ItemType Directory -Force -Path $backupDir | Out-Null
$origApk = Join-Path $backupDir "$($meta.Package).base.apk"
function Assert-OriginalApk([string]$Path) {
    python $patchPy --check-original $Path $meta.Package $installedVersion $meta.ProxyName $meta.ModName $meta.OrigName
    if ($LASTEXITCODE -ne 0) { throw "Expected an intact unmodified backup of the installed game version: $Path" }
}
if (!(Test-Path -LiteralPath $origApk)) {
    Write-Host "Backing up your original $($meta.Package) base.apk from Quest 3..."
    $partial = "$origApk.$([guid]::NewGuid().ToString('N')).part"
    try {
        & $adb @adbPrefix pull $remoteApk $partial
        if ($LASTEXITCODE -ne 0) { throw "Failed to pull $remoteApk" }
        Assert-OriginalApk $partial
        [IO.File]::Move($partial, $origApk)
    } finally {
        if (Test-Path -LiteralPath $partial) { Remove-Item -LiteralPath $partial -Force }
    }
} else {
    Assert-OriginalApk $origApk
    Write-Host "Using existing original backup: $origApk"
}

$outApk = Join-Path $backupDir "$($meta.Package).comfort.apk"
Write-Host "Patching and signing your APK locally (zero compilation required)..."
python $patchPy $origApk $outApk `
    "replace:lib/arm64-v8a/$($meta.ProxyName)=$proxySo" `
    "copy_from_orig:lib/arm64-v8a/$($meta.OrigName)=lib/arm64-v8a/$($meta.ProxyName)" `
    "add:lib/arm64-v8a/$($meta.ModName)=$modSo"
if ($LASTEXITCODE -ne 0) { throw "APK patching failed" }

Write-Host "Installing patched APK on Quest 3..."
& $swapPs1 -Package $meta.Package -ApkPath $outApk -BackupApkPath $origApk -Device $Device
if ($LASTEXITCODE -ne 0) { throw "APK swap failed" }

Write-Host "`nDone! On first launch in Quest 3, click 'Open App' on the Unofficial App dialog (do NOT click Restore)."
