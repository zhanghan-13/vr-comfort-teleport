param(
    [string]$GameDir = $env:BLADE_AND_SORCERY_DIR,
    [string]$SaveDir = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\BladeAndSorcery\Saves\Default'),
    [int]$TimeoutSeconds = 180
)
$ErrorActionPreference = 'Stop'
if (Get-Process BladeAndSorcery -ErrorAction SilentlyContinue) { throw 'Exit Blade & Sorcery before testing.' }
$steam = Get-Process steam -ErrorAction Stop | Select-Object -First 1
if (!$GameDir) { $GameDir = Join-Path (Split-Path $steam.Path) 'steamapps\common\Blade & Sorcery' }
$projectDir = Split-Path $PSScriptRoot -Parent
$installed = Join-Path $GameDir 'BladeAndSorcery_Data\StreamingAssets\Mods\ComfortTeleport\ComfortTeleport.dll'
$built = Join-Path $projectDir 'dist\ComfortTeleport\ComfortTeleport.dll'
if ((Get-FileHash -LiteralPath $installed).Hash -ne (Get-FileHash -LiteralPath $built).Hash) {
    throw 'Install the current build before testing.'
}

# New directory per run. Never read an old success log or overwrite a previous backup.
$backup = Join-Path $projectDir ('backups\arena-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $backup | Out-Null
Copy-Item -LiteralPath (Join-Path $SaveDir 'Options.opt') -Destination $backup
$log = Join-Path $backup 'runtime.log'
Write-Host "Sandbox log and options backup: $backup"
$arguments = '-applaunch 629730 -vrmode OpenVR -level Arena -gamemode Sandbox -skipintro ' +
    '-skipmodswarning -skipsandboxspoilwarning -playerheight 175 -comfortteleport-selftest -logFile "' + $log + '"'
Start-Process -FilePath $steam.Path -ArgumentList $arguments -WindowStyle Hidden
$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
do {
    Start-Sleep -Seconds 1
    $running = Get-Process BladeAndSorcery -ErrorAction SilentlyContinue
    if (!$running -and (Test-Path -LiteralPath $log)) { break }
} while ((Get-Date) -lt $deadline)
if ($running) { throw "Test still running. After exit, restore Options.opt from $backup." }
if (!(Test-Path -LiteralPath $log)) { throw 'Steam did not start the sandbox test. Check launch options.' }
& (Join-Path $PSScriptRoot 'finalize-verification.ps1') -GameDir $GameDir -SaveDir $SaveDir -BackupDir $backup -RuntimeLog $log
