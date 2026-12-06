param(
    [switch]$Tests,
    [string]$GameDir = $env:BLADE_AND_SORCERY_DIR,
    [string]$CompilerPath = $env:CSC_PATH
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
        if (Test-Path (Join-Path $c 'BladeAndSorcery_Data\Managed\ThunderRoad.dll')) { return $c }
    }
    throw 'Could not locate Blade & Sorcery installation. Pass -GameDir "<path to Blade & Sorcery>" or set $env:BLADE_AND_SORCERY_DIR.'
}

function Find-Csc {
    if ($CompilerPath -and (Test-Path $CompilerPath)) { return $CompilerPath }
    $cmd = Get-Command csc.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $vsRoots = @(
        'C:\Program Files\Microsoft Visual Studio\2022',
        'C:\Program Files (x86)\Microsoft Visual Studio\2022',
        'C:\Program Files (x86)\Microsoft Visual Studio\2019'
    )
    foreach ($root in $vsRoots) {
        if (Test-Path $root) {
            $found = Get-ChildItem $root -Recurse -Filter csc.exe -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($found) { return $found.FullName }
        }
    }
    throw 'Could not locate Roslyn csc.exe (C# 9+). Pass -CompilerPath "<path to csc.exe>" or set $env:CSC_PATH.'
}

$resolvedGame = Find-GameDir
$managed = Join-Path $resolvedGame 'BladeAndSorcery_Data\Managed'
$compiler = Find-Csc
$outputDir = Join-Path $projectDir 'dist\ComfortTeleport'
New-Item -ItemType Directory -Path $outputDir -Force | Out-Null

# Compile against the exact game's assemblies, not the host .NET runtime.
$references = @('mscorlib','netstandard','System','System.Core','Newtonsoft.Json','ThunderRoad','ThunderRoad.Utilities','UnityEngine','UnityEngine.CoreModule','UnityEngine.PhysicsModule','UnityEngine.XRModule','UnityEngine.InputLegacyModule','UnityEngine.IMGUIModule','UnityEngine.UIModule','UnityEngine.UI','UnityEngine.AIModule','UnityEngine.ParticleSystemModule','UnityEngine.VFXModule','UnityEngine.AudioModule','UnityEngine.AnimationModule','UnityEngine.TextRenderingModule')
$argsList = @('/nologo','/nostdlib+','/target:library','/langversion:9','/optimize+','/deterministic+','/warn:4',('/out:' + (Join-Path $outputDir 'ComfortTeleport.dll')))
foreach ($name in $references) { $argsList += '/reference:' + (Join-Path $managed ($name + '.dll')) }
$argsList += (Get-ChildItem -LiteralPath (Join-Path $projectDir 'src') -Filter '*.cs').FullName
& $compiler @argsList
if ($LASTEXITCODE -ne 0) { throw 'Mod compilation failed' }
Copy-Item -LiteralPath (Join-Path $projectDir 'manifest.json') -Destination $outputDir -Force
Get-FileHash -LiteralPath (Join-Path $outputDir 'ComfortTeleport.dll') -Algorithm SHA256
if ($Tests) {
    $testExe = Join-Path $projectDir 'tests\InputTests.exe'
    & $compiler /nologo /target:exe /langversion:9 ('/out:' + $testExe) (Join-Path $projectDir 'src\InputGate.cs') (Join-Path $projectDir 'tests\InputTests.cs')
    if ($LASTEXITCODE -ne 0) { throw 'Test compilation failed' }
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw 'Input tests failed' }
    $movementExe = Join-Path $projectDir 'tests\MovementTests.exe'
    & $compiler /nologo /target:exe /langversion:9 ('/out:' + $movementExe) (Join-Path $projectDir 'src\InputGate.cs') (Join-Path $projectDir 'src\MovementPolicy.cs') (Join-Path $projectDir 'tests\MovementTests.cs')
    if ($LASTEXITCODE -ne 0) { throw 'Movement test compilation failed' }
    & $movementExe
    if ($LASTEXITCODE -ne 0) { throw 'Movement tests failed' }
}
