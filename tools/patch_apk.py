import glob, os, re, sys, zipfile, subprocess, shutil

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))

def _find_sdk_tool(tool_name):
    found = shutil.which(tool_name)
    if found:
        return found
    sdk_roots = [
        os.environ.get("ANDROID_SDK_ROOT", ""),
        os.environ.get("ANDROID_HOME", ""),
        os.path.join(os.environ.get("LOCALAPPDATA", ""), "Android", "Sdk"),
    ]
    for root in sdk_roots:
        if not root:
            continue
        matches = sorted(glob.glob(os.path.join(root, "build-tools", "*", tool_name)), reverse=True)
        if matches:
            return matches[0]
    raise FileNotFoundError(f"Could not locate {tool_name}. Install Android SDK Build-Tools or add it to PATH.")

def _find_java_home():
    candidates = [
        os.environ.get("JAVA_HOME", ""),
        r"C:\Program Files\Android\Android Studio\jbr",
    ]
    candidates += sorted(glob.glob(r"C:\Program Files\Eclipse Adoptium\jdk-*"), reverse=True)
    candidates += sorted(glob.glob(r"C:\Program Files\Java\jdk-*"), reverse=True)
    for candidate in candidates:
        if candidate and os.path.isdir(candidate):
            return candidate
    return ""

def _ensure_keystore(keystore_path, env):
    if os.path.exists(keystore_path):
        return
    os.makedirs(os.path.dirname(os.path.abspath(keystore_path)), exist_ok=True)
    keytool = shutil.which("keytool", path=env.get("PATH", ""))
    if not keytool and JAVA_HOME:
        cand = os.path.join(JAVA_HOME, "bin", "keytool.exe" if os.name == "nt" else "keytool")
        if os.path.exists(cand):
            keytool = cand
    if not keytool:
        raise FileNotFoundError("Could not locate keytool to auto-generate local signing keystore. Install JDK or Android Studio.")
    print(f"Generating local signing keystore: {keystore_path}")
    subprocess.run([
        keytool, "-genkeypair", "-v",
        "-keystore", keystore_path,
        "-storepass", "comfortmod",
        "-keypass", "comfortmod",
        "-alias", "comfortmod",
        "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
        "-dname", "CN=VRComfortTeleport, OU=Local, O=Local, L=Local, ST=Local, C=US"
    ], check=True, env=env)

ZIPALIGN = _find_sdk_tool("zipalign.exe" if os.name == "nt" else "zipalign")
APKSIGNER = _find_sdk_tool("apksigner.bat" if os.name == "nt" else "apksigner")
JAVA_HOME = _find_java_home()
KEYSTORE = os.environ.get("COMFORT_KEYSTORE", os.path.join(SCRIPT_DIR, "mod-debug.keystore"))

def patch_apk(orig_apk, out_apk, replacements, additions, copy_from_orig=None):
    """
    orig_apk: original backed-up base.apk
    out_apk: final aligned + signed APK
    replacements: dict of {apk_entry_path: local_file_path}
    additions: dict of {apk_entry_path: (local_file_path, compress_type)}
    copy_from_orig: dict of {new_apk_entry_path: existing_apk_entry_path_in_orig}
    """
    copy_from_orig = copy_from_orig or {}
    os.makedirs(os.path.dirname(os.path.abspath(out_apk)), exist_ok=True)
    unsigned_apk = out_apk + ".unsigned.apk"
    aligned_apk = out_apk + ".aligned.apk"

    with zipfile.ZipFile(orig_apk, 'r') as zin, zipfile.ZipFile(unsigned_apk, 'w') as zout:
        copied_data = {}
        for new_fn, src_fn in copy_from_orig.items():
            src_info = zin.getinfo(src_fn)
            copied_data[new_fn] = (zin.read(src_info), src_info.compress_type)

        for info in zin.infolist():
            fn = info.filename
            if fn.startswith("META-INF/") and (
                fn.endswith(".SF") or fn.endswith(".RSA") or fn.endswith(".DSA")
                or fn.endswith(".EC") or fn == "META-INF/MANIFEST.MF"
            ):
                continue
            if fn in replacements:
                with open(replacements[fn], 'rb') as rf:
                    data = rf.read()
                zi = zipfile.ZipInfo(fn)
                zi.compress_type = info.compress_type
                zout.writestr(zi, data)
            else:
                data = zin.read(info)
                zi = zipfile.ZipInfo(fn)
                zi.compress_type = info.compress_type
                zout.writestr(zi, data)

        for new_fn, (data, ctype) in copied_data.items():
            zi = zipfile.ZipInfo(new_fn)
            zi.compress_type = ctype
            zout.writestr(zi, data)

        for fn, (local_path, ctype) in additions.items():
            with open(local_path, 'rb') as af:
                data = af.read()
            zi = zipfile.ZipInfo(fn)
            zi.compress_type = ctype
            zout.writestr(zi, data)

    if os.path.exists(aligned_apk):
        os.remove(aligned_apk)
    subprocess.run([ZIPALIGN, "-f", "-p", "4", unsigned_apk, aligned_apk], check=True)
    os.remove(unsigned_apk)

    env = os.environ.copy()
    if JAVA_HOME:
        env["JAVA_HOME"] = JAVA_HOME
        env["PATH"] = os.path.join(JAVA_HOME, "bin") + os.pathsep + env.get("PATH", "")

    _ensure_keystore(KEYSTORE, env)

    subprocess.run([
        APKSIGNER, "sign",
        "--ks", KEYSTORE,
        "--ks-pass", "pass:comfortmod",
        "--key-pass", "pass:comfortmod",
        "--ks-key-alias", "comfortmod",
        "--v1-signing-enabled", "true",
        "--v2-signing-enabled", "true",
        "--v3-signing-enabled", "true",
        "--out", out_apk,
        aligned_apk
    ], check=True, env=env)
    os.remove(aligned_apk)
    print(f"Successfully built & signed: {out_apk}")

def check_original(path, package, version, proxy, mod, renamed):
    # A cached backup can predate a game update or be an interrupted adb pull.
    aapt = _find_sdk_tool("aapt2.exe" if os.name == "nt" else "aapt2")
    info = subprocess.check_output([aapt, "dump", "badging", path], encoding="utf-8", errors="replace")
    identity = re.search(r"^package: name='([^']+)' versionCode='(\d+)'", info, re.MULTILINE)
    if not identity or identity.groups() != (package, version):
        raise ValueError(f"Backup does not match {package} versionCode={version}. Keep it separately.")
    with zipfile.ZipFile(path) as z:
        libs = {name.removeprefix("lib/arm64-v8a/") for name in z.namelist() if name.startswith("lib/arm64-v8a/")}
        if proxy not in libs or mod in libs or renamed in libs or z.testzip() is not None:
            raise ValueError("Original APK is incomplete or already modified")
    env = os.environ.copy()
    if JAVA_HOME:
        env["JAVA_HOME"] = JAVA_HOME
    subprocess.run([APKSIGNER, "verify", path], check=True, env=env)


if __name__ == "__main__":
    if sys.argv[1:2] == ["--check-original"]:
        check_original(*sys.argv[2:])
        sys.exit(0)
    # Usage: patch_apk.py <orig> <out> <replace|add|add_stored|copy_from_orig>:<apk_path>=<src> ...
    orig, out = sys.argv[1], sys.argv[2]
    repl, add, copy_orig = {}, {}, {}
    for arg in sys.argv[3:]:
        kind, rest = arg.split(":", 1)
        apk_p, src_p = rest.split("=", 1)
        if kind == "replace":
            repl[apk_p] = src_p
        elif kind == "add":
            add[apk_p] = (src_p, zipfile.ZIP_DEFLATED)
        elif kind == "add_stored":
            add[apk_p] = (src_p, zipfile.ZIP_STORED)
        elif kind == "copy_from_orig":
            copy_orig[apk_p] = src_p
        else:
            raise ValueError(f"Unknown patch op: {kind}")
    patch_apk(orig, out, repl, add, copy_orig)
