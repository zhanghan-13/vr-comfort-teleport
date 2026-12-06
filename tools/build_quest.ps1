$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$clang = Join-Path $PSScriptRoot "ndk\android-ndk-r27c\toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android29-clang++.cmd"
if ($env:ANDROID_NDK_CLANG -and (Test-Path $env:ANDROID_NDK_CLANG)) {
    $clang = $env:ANDROID_NDK_CLANG
}
$patch = Join-Path $PSScriptRoot "patch_apk.py"

$bmDir = Join-Path $root "games\batman-arkham-shadow"
$w2Dir = Join-Path $root "games\asgards-wrath-2"
New-Item -ItemType Directory -Force -Path "$bmDir\build", "$w2Dir\build" | Out-Null

Write-Host "=== Building Batman: Arkham Shadow Comfort Teleport ==="
& $clang -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -std=c++17 -static-libstdc++ -o "$bmDir\build\libmain.so" "$bmDir\loader\main_proxy.cpp" -llog -ldl
if ($LASTEXITCODE -ne 0) { throw "batman libmain failed" }
& $clang -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -std=c++17 -static-libstdc++ -o "$bmDir\build\libcomfort_batman.so" "$bmDir\src\mod_main.cpp" -llog -ldl
if ($LASTEXITCODE -ne 0) { throw "batman mod failed" }

$bmOrig = Join-Path $root "backups\original-apks\com.camouflaj.manta.base.apk"
if (Test-Path $bmOrig) {
    python $patch $bmOrig "$bmDir\build\com.camouflaj.manta.comfort.apk" `
        "replace:lib/arm64-v8a/libmain.so=$bmDir\build\libmain.so" `
        "copy_from_orig:lib/arm64-v8a/libmain_orig.so=lib/arm64-v8a/libmain.so" `
        "add:lib/arm64-v8a/libcomfort_batman.so=$bmDir\build\libcomfort_batman.so"
    if ($LASTEXITCODE -ne 0) { throw "batman apk patch failed" }
}

Write-Host "=== Building Asgard's Wrath 2 Comfort Teleport ==="
& $clang -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -std=c++17 -static-libstdc++ -o "$w2Dir\build\libplaycore.so" "$w2Dir\loader\playcore_proxy.cpp" -llog -ldl
if ($LASTEXITCODE -ne 0) { throw "wrath2 libplaycore failed" }
& $clang -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -std=c++17 -static-libstdc++ -o "$w2Dir\build\libcomfort_wrath2.so" "$w2Dir\src\mod_main.cpp" -llog -ldl
if ($LASTEXITCODE -ne 0) { throw "wrath2 mod failed" }

$w2Orig = Join-Path $root "backups\original-apks\com.Sanzaru.Wrath2.base.apk"
if (Test-Path $w2Orig) {
    python $patch $w2Orig "$w2Dir\build\com.Sanzaru.Wrath2.comfort.apk" `
        "replace:lib/arm64-v8a/libplaycore.so=$w2Dir\build\libplaycore.so" `
        "copy_from_orig:lib/arm64-v8a/libplaycore_orig.so=lib/arm64-v8a/libplaycore.so" `
        "add:lib/arm64-v8a/libcomfort_wrath2.so=$w2Dir\build\libcomfort_wrath2.so"
    if ($LASTEXITCODE -ne 0) { throw "wrath2 apk patch failed" }
}

Write-Host "All Quest 3 builds succeeded!"
