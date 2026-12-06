$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$clang = Join-Path $root "tools\ndk\android-ndk-r27c\toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android29-clang++.cmd"
$patch = Join-Path $root "tools\patch_apk.py"

Write-Host "=== Building Batman: Arkham Shadow Comfort Teleport ==="
& $clang -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -std=c++17 -static-libstdc++ -o "$root\batman\build\libmain.so" "$root\batman\loader\main_proxy.cpp" -llog -ldl
if ($LASTEXITCODE -ne 0) { throw "batman libmain failed" }
& $clang -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -std=c++17 -static-libstdc++ -o "$root\batman\build\libcomfort_batman.so" "$root\batman\src\mod_main.cpp" -llog -ldl
if ($LASTEXITCODE -ne 0) { throw "batman mod failed" }
python $patch "$root\backups\original-apks\com.camouflaj.manta.base.apk" "$root\batman\build\com.camouflaj.manta.comfort.apk" `
    "replace:lib/arm64-v8a/libmain.so=$root\batman\build\libmain.so" `
    "add:lib/arm64-v8a/libmain_orig.so=$root\work\batman\libmain.so" `
    "add:lib/arm64-v8a/libcomfort_batman.so=$root\batman\build\libcomfort_batman.so"
if ($LASTEXITCODE -ne 0) { throw "batman apk patch failed" }

Write-Host "=== Building Asgard's Wrath 2 Comfort Teleport ==="
& $clang -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -std=c++17 -static-libstdc++ -o "$root\wrath2\build\libplaycore.so" "$root\wrath2\loader\playcore_proxy.cpp" -llog -ldl
if ($LASTEXITCODE -ne 0) { throw "wrath2 libplaycore failed" }
& $clang -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -std=c++17 -static-libstdc++ -o "$root\wrath2\build\libcomfort_wrath2.so" "$root\wrath2\src\mod_main.cpp" -llog -ldl
if ($LASTEXITCODE -ne 0) { throw "wrath2 mod failed" }
python $patch "$root\backups\original-apks\com.Sanzaru.Wrath2.base.apk" "$root\wrath2\build\com.Sanzaru.Wrath2.comfort.apk" `
    "replace:lib/arm64-v8a/libplaycore.so=$root\wrath2\build\libplaycore.so" `
    "add:lib/arm64-v8a/libplaycore_orig.so=$root\work\wrath2\libplaycore.so" `
    "add:lib/arm64-v8a/libcomfort_wrath2.so=$root\wrath2\build\libcomfort_wrath2.so"
if ($LASTEXITCODE -ne 0) { throw "wrath2 apk patch failed" }

Write-Host "All builds succeeded!"
