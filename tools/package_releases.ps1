param(
    [string]$BladeAndSorceryDist = "",
    [string]$OutputDir = ""
)
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$outDir = if ($OutputDir) { [IO.Path]::GetFullPath($OutputDir) } else { Join-Path $root "dist\releases" }
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

# 1. Blade & Sorcery (PCVR) Release Zip
$bsStage = Join-Path $outDir ("_stage_bs_" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path "$bsStage\ComfortTeleport" | Out-Null
$bsLocalDist = Join-Path $root "games\blade-and-sorcery\dist\ComfortTeleport"
$bsBinDir = if (Test-Path (Join-Path $bsLocalDist "ComfortTeleport.dll")) { $bsLocalDist } else { $BladeAndSorceryDist }
if ($bsBinDir -and (Test-Path (Join-Path $bsBinDir "ComfortTeleport.dll"))) {
    Copy-Item (Join-Path $bsBinDir "ComfortTeleport.dll") "$bsStage\ComfortTeleport\" -Force
    Copy-Item (Join-Path $root "games\blade-and-sorcery\manifest.json") "$bsStage\ComfortTeleport\" -Force
    Copy-Item (Join-Path $root "games\blade-and-sorcery\README.md") "$bsStage\" -Force
    Copy-Item (Join-Path $root "games\blade-and-sorcery\install.ps1") "$bsStage\" -Force
    Compress-Archive -Path "$bsStage\*" -DestinationPath (Join-Path $outDir "ComfortTeleport-BladeAndSorcery-v0.3.0.zip") -Force
    Write-Host "Packaged ComfortTeleport-BladeAndSorcery-v0.3.0.zip"
} else {
    Write-Warning "ComfortTeleport.dll not found; skipping Blade & Sorcery release zip."
}
Remove-Item -Recurse -Force $bsStage

# 2. Quest 3 Release Zip Builder (contains ONLY our compiled open-source .so + 1-click installer, ZERO copyrighted game files)
function Build-QuestRelease([string]$gameKey, [string]$zipName, [string]$gameDir, [string[]]$soFiles, [string]$readmePath) {
    $stage = Join-Path $outDir ("_stage_$gameKey-" + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path "$stage\prebuilt" | Out-Null
    foreach ($so in $soFiles) {
        $src = Join-Path $gameDir "build\$so"
        if (!(Test-Path $src)) { throw "Missing compiled binary: $src (build first)" }
        Copy-Item $src "$stage\prebuilt\" -Force
    }
    Copy-Item (Join-Path $PSScriptRoot "install_quest_mod.ps1") "$stage\" -Force
    Copy-Item (Join-Path $PSScriptRoot "patch_apk.py") "$stage\" -Force
    Copy-Item (Join-Path $PSScriptRoot "quest_apk_swap.ps1") "$stage\" -Force
    Copy-Item (Join-Path $PSScriptRoot "restore_quest.ps1") "$stage\" -Force
    Copy-Item (Join-Path $PSScriptRoot "run_live_test.ps1") "$stage\" -Force
    Copy-Item $readmePath "$stage\README.md" -Force

    # Thin 1-click wrapper scripts for end users (both .ps1 and double-click .bat!)
    Set-Content -Path "$stage\install.ps1" -Encoding UTF8 -Value "param([string]`$Device = `$env:QUEST_SERIAL)`n& `"`$PSScriptRoot\install_quest_mod.ps1`" -Game $gameKey -Device `$Device"
    Set-Content -Path "$stage\restore.ps1" -Encoding UTF8 -Value "param([string]`$Device = `$env:QUEST_SERIAL)`n& `"`$PSScriptRoot\restore_quest.ps1`" -Game $gameKey -Device `$Device"
    Set-Content -Path "$stage\install.bat" -Encoding ASCII -Value "@echo off`r`npowershell -NoProfile -ExecutionPolicy Bypass -File `"%~dp0install.ps1`" %*`r`npause"
    Set-Content -Path "$stage\restore.bat" -Encoding ASCII -Value "@echo off`r`npowershell -NoProfile -ExecutionPolicy Bypass -File `"%~dp0restore.ps1`" %*`r`npause"

    Compress-Archive -Path "$stage\*" -DestinationPath (Join-Path $outDir $zipName) -Force
    Remove-Item -Recurse -Force $stage
    Write-Host "Packaged $zipName"
}

Build-QuestRelease "batman" "ComfortTeleport-Quest3-Batman-v1.3.zip" `
    (Join-Path $root "games\batman-arkham-shadow") `
    @("libmain.so", "libcomfort_batman.so") `
    (Join-Path $root "games\batman-arkham-shadow\README.md")

Build-QuestRelease "wrath2" "ComfortTeleport-Quest3-Wrath2-v1.3.zip" `
    (Join-Path $root "games\asgards-wrath-2") `
    @("libplaycore.so", "libcomfort_wrath2.so") `
    (Join-Path $root "games\asgards-wrath-2\README.md")

Get-ChildItem $outDir -File | Select-Object Name, Length
