param(
    [switch]$StageForRestart,
    [string]$GameDir = $env:BLADE_AND_SORCERY_DIR
)
$ErrorActionPreference = 'Stop'
$projectDir = $PSScriptRoot

function Find-GameDir {
    $candidates = @()
    if ($GameDir) { $candidates += $GameDir }
    try {
        $steamPath = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction Stop).SteamPath
        if ($steamPath) {
            $candidates += (Join-Path $steamPath 'steamapps\common\Blade & Sorcery')
            $vdf = Join-Path $steamPath 'steamapps\libraryfolders.vdf'
            if (Test-Path $vdf) {
                $matches = Select-String -Path $vdf -Pattern '"path"\s+"([^"]+)"' -AllMatches
                foreach ($m in $matches.Matches) {
                    $lib = $m.Groups[1].Value -replace '\\\\', '\'
                    $candidates += (Join-Path $lib 'steamapps\common\Blade & Sorcery')
                }
            }
        }
    } catch {}
    $candidates += @(
        'C:\Program Files (x86)\Steam\steamapps\common\Blade & Sorcery',
        'D:\Program Files (x86)\Steam\steamapps\common\Blade & Sorcery',
        'D:\SteamLibrary\steamapps\common\Blade & Sorcery'
    )
    foreach ($c in $candidates | Select-Object -Unique) {
        if (Test-Path (Join-Path $c 'BladeAndSorcery_Data\StreamingAssets\Mods')) { return $c }
    }
    throw 'Could not locate Blade & Sorcery installation. Pass -GameDir "<path to Blade & Sorcery>" or copy ComfortTeleport/ manually into BladeAndSorcery_Data\StreamingAssets\Mods\.'
}

$resolvedGame = Find-GameDir
$modsDir = Join-Path $resolvedGame 'BladeAndSorcery_Data\StreamingAssets\Mods'
$destination = Join-Path $modsDir 'ComfortTeleport'

$sourceDir = if (Test-Path (Join-Path $projectDir 'ComfortTeleport\ComfortTeleport.dll')) {
    Join-Path $projectDir 'ComfortTeleport'
} else {
    Join-Path $projectDir 'dist\ComfortTeleport'
}
$gameRunning = [bool](Get-Process BladeAndSorcery -ErrorAction SilentlyContinue)
if ($gameRunning -and !$StageForRestart) { throw 'Close Blade & Sorcery before installing, or use -StageForRestart to prepare the next launch.' }
if (!(Test-Path -LiteralPath (Join-Path $sourceDir 'ComfortTeleport.dll'))) { throw 'ComfortTeleport.dll not found. Download a Release zip or run build.ps1 first.' }
$backupDir = Join-Path $projectDir ('backups\install-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $backupDir -Force | Out-Null
if ($StageForRestart) {
    if (Test-Path -LiteralPath (Join-Path $modsDir 'Blink')) { throw 'Disable Blink after exiting the game before using staged updates.' }
    $expected = [IO.Path]::GetFullPath((Join-Path $modsDir 'ComfortTeleport'))
    if ((Resolve-Path -LiteralPath $destination).Path -ne $expected -or
        (Get-Item -LiteralPath $destination).Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) { throw 'Unexpected mod directory' }
    Copy-Item -LiteralPath $destination -Destination (Join-Path $backupDir 'ComfortTeleport') -Recurse
    foreach ($name in @('ComfortTeleport.dll', 'manifest.json')) {
        $sourceFile = Join-Path $sourceDir $name
        $targetFile = Join-Path $destination $name
        $temporaryFile = Join-Path $destination ($name + '.staged')
        Copy-Item -LiteralPath $sourceFile -Destination $temporaryFile -Force
        if ((Get-FileHash -LiteralPath $sourceFile).Hash -ne (Get-FileHash -LiteralPath $temporaryFile).Hash) { throw 'Staged file hash mismatch' }
        if (Test-Path -LiteralPath $targetFile) { [IO.File]::Replace($temporaryFile, $targetFile, (Join-Path $backupDir ('replaced-' + $name))) }
        else { [IO.File]::Move($temporaryFile, $targetFile) }
        if ((Get-FileHash -LiteralPath $sourceFile).Hash -ne (Get-FileHash -LiteralPath $targetFile).Hash) { throw 'Installed hash mismatch' }
    }
    [pscustomobject]@{ Installed=$destination; Backups=$backupDir; RequiresRestart=$gameRunning; Sha256=(Get-FileHash -LiteralPath (Join-Path $destination 'ComfortTeleport.dll')).Hash } | ConvertTo-Json | Tee-Object -FilePath (Join-Path $projectDir 'installation.json')
    return
}
foreach ($folderName in @('Blink', 'ComfortTeleport')) {
    $candidate = Join-Path $modsDir $folderName
    if (Test-Path -LiteralPath $candidate) {
        $resolved = (Resolve-Path -LiteralPath $candidate).Path
        $expected = [IO.Path]::GetFullPath((Join-Path $modsDir $folderName))
        if ($resolved -ne $expected -or !(Split-Path -Path $resolved -Parent).Equals($modsDir, [StringComparison]::OrdinalIgnoreCase)) { throw 'Unexpected mod backup path' }
        Move-Item -LiteralPath $resolved -Destination (Join-Path $backupDir $folderName)
    }
}
New-Item -ItemType Directory -Path $destination -Force | Out-Null
foreach ($name in @('ComfortTeleport.dll','manifest.json')) {
    Copy-Item -LiteralPath (Join-Path $sourceDir $name) -Destination (Join-Path $destination $name)
    if ((Get-FileHash -LiteralPath (Join-Path $sourceDir $name)).Hash -ne (Get-FileHash -LiteralPath (Join-Path $destination $name)).Hash) { throw 'Installed hash mismatch' }
}
[pscustomobject]@{ Installed=$destination; Backups=$backupDir; Sha256=(Get-FileHash -LiteralPath (Join-Path $destination 'ComfortTeleport.dll')).Hash } | ConvertTo-Json | Tee-Object -FilePath (Join-Path $projectDir 'installation.json')
