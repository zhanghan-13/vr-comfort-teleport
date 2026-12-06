param(
    [string]$GameDir = $env:BLADE_AND_SORCERY_DIR
)
$ErrorActionPreference = 'Stop'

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
    throw 'Could not locate Blade & Sorcery installation. Pass -GameDir "<path to Blade & Sorcery>".'
}

$modsDir = Join-Path (Find-GameDir) 'BladeAndSorcery_Data\StreamingAssets\Mods'
if (Get-Process BladeAndSorcery -ErrorAction SilentlyContinue) { throw 'Close Blade & Sorcery first.' }
$target = Join-Path $modsDir 'ComfortTeleport'
if (Test-Path -LiteralPath $target) {
    $resolved = (Resolve-Path -LiteralPath $target).Path
    if ($resolved -ne [IO.Path]::GetFullPath($target) -or !(Split-Path -Path $resolved -Parent).Equals($modsDir, [StringComparison]::OrdinalIgnoreCase)) { throw 'Unexpected mod path' }
    $backup = Join-Path $PSScriptRoot ('backups\uninstalled-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
    New-Item -ItemType Directory -Path $backup -Force | Out-Null
    Move-Item -LiteralPath $resolved -Destination (Join-Path $backup 'ComfortTeleport')
    Write-Output ('Moved Comfort Teleport to ' + $backup)
}
