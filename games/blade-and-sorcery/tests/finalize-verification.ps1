param(
    [Parameter(Mandatory=$true)][string]$GameDir,
    [string]$SaveDir = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\BladeAndSorcery\Saves\Default'),
    [string]$BackupDir = (Join-Path $PSScriptRoot '..\backups\before-runtime-tests'),
    [string]$RuntimeLog = (Join-Path $PSScriptRoot 'runtime-final.log')
)
$ErrorActionPreference = 'Stop'
if (Get-Process BladeAndSorcery -ErrorAction SilentlyContinue) { throw 'Wait until the test game has exited before restoring settings.' }
$projectDir = Split-Path $PSScriptRoot -Parent
$options = Join-Path $SaveDir 'Options.opt'
$original = Join-Path $BackupDir 'Options.opt'
if (Test-Path -LiteralPath $options) {
    Copy-Item -LiteralPath $options -Destination (Join-Path $BackupDir 'Options.after.opt') -Force
}
Copy-Item -LiteralPath $original -Destination $options -Force
if ((Get-FileHash -LiteralPath $options).Hash -ne (Get-FileHash -LiteralPath $original).Hash) { throw 'Options restore failed' }
$installedDir = Join-Path $GameDir 'BladeAndSorcery_Data\StreamingAssets\Mods\ComfortTeleport'
$installedHash = (Get-FileHash -LiteralPath (Join-Path $installedDir 'ComfortTeleport.dll')).Hash
$builtHash = (Get-FileHash -LiteralPath (Join-Path $projectDir 'dist\ComfortTeleport\ComfortTeleport.dll')).Hash
if ($installedHash -ne $builtHash) { throw 'Installed DLL differs from tested build' }
$runtimeText = Get-Content -LiteralPath $RuntimeLog -Raw
function Get-PassedCount([string]$Suite, [int]$Minimum) {
    $results = [regex]::Matches($runtimeText, "\[ComfortTeleport $Suite\] RESULT passed=(\d+) failed=(\d+)")
    if ($results.Count -ne 1 -or [int]$results[0].Groups[1].Value -lt $Minimum -or [int]$results[0].Groups[2].Value -ne 0) {
        throw "Missing, incomplete or failing $Suite results in $RuntimeLog"
    }
    return [int]$results[0].Groups[1].Value
}
[pscustomobject]@{
    OptionsRestored = $true
    InstalledDllSha256 = $installedHash
    EngineTestsPassed = Get-PassedCount TEST 56
    OptionTestsPassed = Get-PassedCount OPTIONS 9
    NativeIntegrationTestsPassed = Get-PassedCount INTEGRATION 19
    RuntimeLog = $RuntimeLog
} | ConvertTo-Json | Tee-Object -FilePath (Join-Path $projectDir 'verification.json')
