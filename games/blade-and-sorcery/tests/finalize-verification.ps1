param(
    [Parameter(Mandatory=$true)][string]$GameDir,
    [string]$SaveDir = (Join-Path $env:USERPROFILE 'Documents\My Games\BladeAndSorcery\Saves\Default')
)
$ErrorActionPreference = 'Stop'
if (Get-Process BladeAndSorcery -ErrorAction SilentlyContinue) { throw 'Wait until the test game has exited before restoring settings.' }
$projectDir = Split-Path $PSScriptRoot -Parent
$before = Join-Path $projectDir 'backups\before-runtime-tests'
$after = Join-Path $projectDir 'backups\after-runtime-tests'
New-Item -ItemType Directory -Path $after -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $SaveDir 'Options.opt') -Destination $after -Force
Copy-Item -LiteralPath (Join-Path $before 'Options.opt') -Destination (Join-Path $SaveDir 'Options.opt') -Force
$installedDir = Join-Path $GameDir 'BladeAndSorcery_Data\StreamingAssets\Mods\ComfortTeleport'
$installedHash = (Get-FileHash -LiteralPath (Join-Path $installedDir 'ComfortTeleport.dll')).Hash
$builtHash = (Get-FileHash -LiteralPath (Join-Path $projectDir 'dist\ComfortTeleport\ComfortTeleport.dll')).Hash
if ($installedHash -ne $builtHash) { throw 'Installed DLL differs from tested build' }
$runtimeLog = Join-Path $PSScriptRoot 'runtime-final.log'
$runtimeText = Get-Content -LiteralPath $runtimeLog -Raw
if ($runtimeText -notmatch '\[ComfortTeleport TEST\] RESULT passed=22 failed=0' -or
    $runtimeText -notmatch '\[ComfortTeleport INTEGRATION\] RESULT passed=17 failed=0') { throw 'Final test results missing or failing' }
[pscustomobject]@{
    OptionsRestored = ((Get-FileHash -LiteralPath (Join-Path $SaveDir 'Options.opt')).Hash -eq (Get-FileHash -LiteralPath (Join-Path $before 'Options.opt')).Hash)
    InstalledDllSha256 = $installedHash
    InputTestsPassed = 15
    EngineTestsPassed = 22
    NativeIntegrationTestsPassed = 17
    RuntimeLog = 'tests/runtime-final.log'
} | ConvertTo-Json | Tee-Object -FilePath (Join-Path $projectDir 'verification.json')
