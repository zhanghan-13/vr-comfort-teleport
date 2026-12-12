param(
    [string]$Device = $env:QUEST_SERIAL,
    [string]$Clang = $env:ANDROID_NDK_CLANG,
    [switch]$CheckInstalled
)
$ErrorActionPreference = 'Stop'
if (!$Clang) { $Clang = Join-Path $PSScriptRoot '..\tools\ndk\android-ndk-r27c\toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android29-clang++.cmd' }
if (!(Test-Path -LiteralPath $Clang)) { throw 'Set ANDROID_NDK_CLANG to the NDK arm64 clang++ driver.' }
$adbCmd = Get-Command adb -ErrorAction SilentlyContinue
$adb = if ($adbCmd) { $adbCmd.Source } elseif ($env:ANDROID_HOME) { "$env:ANDROID_HOME\platform-tools\adb.exe" } else { "$env:LOCALAPPDATA\Android\Sdk\platform-tools\adb.exe" }
$prefix = @(if ($Device) { '-s'; $Device })
$id = [guid]::NewGuid().ToString('N')
$binary = Join-Path ([IO.Path]::GetTempPath()) "ct-$id"
$remote = "/data/local/tmp/ct-$id"

function Get-InstalledLibraryDir([string]$Package) {
    $path = (& $adb @prefix shell pm path $Package) -join '|'
    if ($LASTEXITCODE -or $path -notmatch '^package:(/data/app/[a-zA-Z0-9_~.=/+-]+)/base\.apk$') {
        throw "No single base APK for $Package"
    }
    return "$($Matches[1])/lib/arm64"
}

$checks = @('test_core','test_wrath_movement','test_batman_movement','test_roundtrip')
if ($CheckInstalled) {
    $bat = Get-InstalledLibraryDir 'com.camouflaj.manta'
    $wrath = Get-InstalledLibraryDir 'com.Sanzaru.Wrath2'
    $checks += 'verify_installed_mods'
}
foreach ($name in $checks) {
    $pushed = $false
    try {
        & $Clang -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -static-libstdc++ "$PSScriptRoot\$name.cpp" -llog -ldl -o $binary
        if ($LASTEXITCODE) { throw "$name compile failed" }
        & $adb @prefix push $binary $remote
        if ($LASTEXITCODE) { throw "Cannot push $name. Check the device and USB debugging authorization." }
        $pushed = $true
        $params = if ($name -eq 'verify_installed_mods') { " '$bat' '$wrath'" } else { '' }
        & $adb @prefix shell "chmod 700 $remote && $remote$params"
        if ($LASTEXITCODE) { throw "$name failed" }
    } finally {
        if (Test-Path -LiteralPath $binary) { Remove-Item -LiteralPath $binary -Force }
        if ($pushed) {
            & $adb @prefix shell "rm -f $remote"
            if ($LASTEXITCODE) { Write-Warning "Could not remove $remote" }
        }
    }
}
