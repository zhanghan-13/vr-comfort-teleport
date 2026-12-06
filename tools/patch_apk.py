import glob, os, sys, zipfile, subprocess, shutil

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
    raise FileNotFoundError(f"Could not locate {tool_name}. Set ANDROID_HOME or add build-tools to PATH.")

def _find_java_home():
    for candidate in (
        os.environ.get("JAVA_HOME", ""),
        r"C:\Program Files\Android\Android Studio\jbr",
    ):
        if candidate and os.path.isdir(candidate):
            return candidate
    return ""

ZIPALIGN = _find_sdk_tool("zipalign.exe" if os.name == "nt" else "zipalign")
APKSIGNER = _find_sdk_tool("apksigner.bat" if os.name == "nt" else "apksigner")
JAVA_HOME = _find_java_home()
KEYSTORE = os.environ.get("COMFORT_KEYSTORE", os.path.join(SCRIPT_DIR, "mod-debug.keystore"))

def patch_apk(orig_apk, out_apk, replacements, additions):
    """
    orig_apk: original backed-up base.apk
    out_apk: final aligned + signed APK
    replacements: dict of {apk_entry_path: local_file_path} (replaces existing entry)
    additions: dict of {apk_entry_path: (local_file_path, compress_type)} (adds new entry)
    """
    os.makedirs(os.path.dirname(out_apk), exist_ok=True)
    unsigned_apk = out_apk + ".unsigned.apk"
    aligned_apk = out_apk + ".aligned.apk"

    with zipfile.ZipFile(orig_apk, 'r') as zin, zipfile.ZipFile(unsigned_apk, 'w') as zout:
        for info in zin.infolist():
            fn = info.filename
            # Strip old signature block entries
            if fn.startswith("META-INF/") and (fn.endswith(".SF") or fn.endswith(".RSA") or fn.endswith(".DSA") or fn.endswith(".EC") or fn == "META-INF/MANIFEST.MF"):
                continue
            if fn in replacements:
                data = open(replacements[fn], 'rb').read()
                zi = zipfile.ZipInfo(fn)
                zi.compress_type = info.compress_type
                zout.writestr(zi, data)
            else:
                data = zin.read(info)
                zi = zipfile.ZipInfo(fn)
                zi.compress_type = info.compress_type
                zout.writestr(zi, data)
        for fn, (local_path, ctype) in additions.items():
            data = open(local_path, 'rb').read()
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

if __name__ == "__main__":
    # Usage: patch_apk.py <orig> <out> <mode:replace|add> <apk_path>=<local_path> ...
    orig, out = sys.argv[1], sys.argv[2]
    repl, add = {}, {}
    for arg in sys.argv[3:]:
        kind, rest = arg.split(":", 1)
        apk_p, loc_p = rest.split("=", 1)
        if kind == "replace":
            repl[apk_p] = loc_p
        elif kind == "add":
            add[apk_p] = (loc_p, zipfile.ZIP_DEFLATED)
        elif kind == "add_stored":
            add[apk_p] = (loc_p, zipfile.ZIP_STORED)
    patch_apk(orig, out, repl, add)
