param(
    [Parameter(Mandatory=$true)][string]$GameDir,
    [Parameter(Mandatory=$true)][string]$CompilerPath
)
$ErrorActionPreference = 'Stop'
$projectDir = Split-Path $PSScriptRoot -Parent
$gameData = Join-Path $GameDir 'BladeAndSorcery_Data'
$harness = Join-Path $projectDir 'tests\engine-harness'
$harnessData = Join-Path $harness 'ComfortTeleportTests_Data'
New-Item -ItemType Directory -Path $harnessData -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $GameDir 'UnityPlayer.dll') -Destination $harness -Force
foreach ($directory in @('MonoBleedingEdge')) {
    if (!(Test-Path -LiteralPath (Join-Path $harness $directory))) { Copy-Item -LiteralPath (Join-Path $GameDir $directory) -Destination $harness -Recurse }
}
foreach ($directory in @('Managed','Resources')) {
    if (!(Test-Path -LiteralPath (Join-Path $harnessData $directory))) { Copy-Item -LiteralPath (Join-Path $gameData $directory) -Destination $harnessData -Recurse }
}
Copy-Item -LiteralPath (Join-Path $gameData 'data.unity3d') -Destination $harnessData -Force
[IO.File]::WriteAllText((Join-Path $harnessData 'app.info'), "ComfortTeleportTests`nComfortTeleportTests")
[IO.File]::WriteAllText((Join-Path $harnessData 'boot.config'), "wait-for-native-debugger=0`ngc-max-time-slice=3`n")
$assemblies = Get-Content -LiteralPath (Join-Path $gameData 'ScriptingAssemblies.json') -Raw | ConvertFrom-Json
$assemblies.names += 'ComfortTeleportTests.dll'
$assemblies.types += 16
$assemblies | ConvertTo-Json -Depth 10 -Compress | Set-Content -LiteralPath (Join-Path $harnessData 'ScriptingAssemblies.json') -Encoding utf8NoBOM
@{root=@(@{assemblyName='ComfortTeleportTests';nameSpace='ComfortTeleport';className='EngineBootstrap';methodName='Run';loadTypes=1;isUnityClass=$false})} | ConvertTo-Json -Depth 10 -Compress | Set-Content -LiteralPath (Join-Path $harnessData 'RuntimeInitializeOnLoads.json') -Encoding utf8NoBOM
$managed = Join-Path $gameData 'Managed'
$argsList = @('/nologo','/nostdlib+','/target:library','/langversion:9','/optimize+',('/out:'+(Join-Path $harnessData 'Managed\ComfortTeleportTests.dll')))
foreach($name in @('mscorlib','netstandard','System','System.Core','Newtonsoft.Json','ThunderRoad','ThunderRoad.Utilities','UnityEngine','UnityEngine.CoreModule','UnityEngine.PhysicsModule','UnityEngine.XRModule','UnityEngine.InputLegacyModule','UnityEngine.IMGUIModule','UnityEngine.UIModule','UnityEngine.UI','UnityEngine.AIModule','UnityEngine.ParticleSystemModule','UnityEngine.VFXModule','UnityEngine.AudioModule','UnityEngine.AnimationModule','UnityEngine.TextRenderingModule')) { $argsList += '/reference:'+(Join-Path $managed ($name+'.dll')) }
$argsList += (Get-ChildItem -LiteralPath (Join-Path $projectDir 'src') -Filter '*.cs').FullName
$argsList += Join-Path $PSScriptRoot 'EngineBootstrap.cs'
& $CompilerPath @argsList
if ($LASTEXITCODE -ne 0) { throw 'Harness build failed' }
& $CompilerPath /nologo /target:winexe ('/out:' + (Join-Path $harness 'ComfortTeleportTests.exe')) (Join-Path $PSScriptRoot 'NativeEngineHost.cs')
if ($LASTEXITCODE -ne 0) { throw 'Native host compilation failed' }
Write-Output $harness
