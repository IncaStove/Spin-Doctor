# SPDX-License-Identifier: GPL-2.0-or-later
"""Build from the original Android wrapper and shared custom-level engine."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED
import argparse
import hashlib
import io
import os
import secrets
import struct
import subprocess
import zlib

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()

parser.add_argument("--tool-dir", type=Path, default=ROOT / "build/android-tools")
parser.add_argument("--signing-dir", type=Path, default=ROOT / "build/android",
                    help="Directory holding the local APK signing key and password")
args = parser.parse_args()
tools = args.tool_dir.resolve()
build = ROOT / "build/personal"
out = ROOT / "dist/Recovery/SpinDoctor.apk"
build.mkdir(parents=True, exist_ok=True)
out.parent.mkdir(parents=True, exist_ok=True)

def find(pattern):
    values = list(tools.glob(pattern))
    if len(values) != 1:
        raise SystemExit(f"Expected exactly one SDK component matching {pattern} under {tools}")
    return values[0]

java = find("jre/*/bin/java.exe")
keytool = java.with_name("keytool.exe")
aapt = find("build-tools/*/aapt2.exe")
android = find("sdk/*/android.jar")
clang = find("ndk/*/toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe")
def call(*argv, env=None):
    subprocess.run([str(value) for value in argv], check=True, env=env)


import sys
call(sys.executable,ROOT/'tools/build_core.py',tools)
app=ROOT/'android-personal/app'
keys=args.signing_dir.resolve()
keys.mkdir(exist_ok=True)
classes = build / "app-classes"
classes.mkdir(exist_ok=True)
desktop=ROOT/'android/java/org/spindoctor/desktop'
call(java, "-jar", tools / "ecj.jar", "-proc:none", "-encoding", "UTF-8", "-source", "8", "-target", "8",
     "-classpath", android, "-d", classes, *sorted(app.glob("*.java")), desktop/'CustomActivity.java',
     desktop/'MenuTheme.java')
dex_dir = build / "dex"
dex_dir.mkdir(exist_ok=True)
call(java, "-cp", aapt.parent / "lib/d8.jar", "com.android.tools.r8.D8",
     "--min-api", "26", "--lib", android, "--output", dex_dir, *sorted(classes.rglob("*.class")))

res=build/'res.zip'
call(aapt,'compile','--dir',app/'res','-o',res)
unsigned=build/'unsigned.apk'
call(aapt,'link','-I',android,'--manifest',app/'AndroidManifest.xml','--version-code','29','--version-name','2.4.12','-o',unsigned,res)
flags=['--target=aarch64-linux-android26','-shared','-O2','-fPIC','-Wl,-z,max-page-size=16384,--strip-all,--no-undefined']
call(clang.with_name('clang.exe'),*flags,'-I',app.parent/'dosbox-pure/libretro-common/include',app/'runner.c','-L',build,'-lretro','-ljnigraphics','-llog','-lm','-o',build/'libspinrunner.so')
blast=build/'blast.o'
call(clang.with_name('clang.exe'),'--target=aarch64-linux-android26','-O2','-fPIC','-c',
     ROOT/'src/third_party/blast.c','-o',blast)
call(clang,*flags,'-std=c++20','-static-libstdc++','-I',ROOT/'src',ROOT/'android/bridge.cpp',
     ROOT/'src/run.cpp',ROOT/'src/ultimate_disc.cpp',blast,'-o',build/'libspin_custom.so')
with ZipFile(unsigned,'a',ZIP_STORED) as z:
    z.write(ROOT/'assets/home.png','assets/home.png')
    z.write(dex_dir/'classes.dex','classes.dex')
    for lib in ['libretro.so','libspinrunner.so','libspin_custom.so']:
        z.write(build/lib,'lib/arm64-v8a/'+lib)
    z.write(app.parent/'dosbox-pure/LICENSE','assets/DOSBox-Pure-LICENSE.txt')
aligned = build / "aligned.apk"
call(aapt.with_name("zipalign.exe"), "-P", "16", "-f", "4", unsigned, aligned)

env = os.environ.copy()
keystore = keys / "local-signing.p12"
password_file = keys / "local-signing.password"
if not password_file.exists():
    password_file.write_text(secrets.token_urlsafe(24))
env["SPIN_SIGN_PASSWORD"] = password_file.read_text().strip()
if not keystore.exists():
    call(keytool, "-genkeypair", "-noprompt", "-storetype", "PKCS12", "-keystore", keystore,
         "-storepass:env", "SPIN_SIGN_PASSWORD", "-alias", "spin", "-dname", "CN=Spin Doctor Local Build",
         "-keyalg", "RSA", "-keysize", "2048", "-validity", "3650", env=env)
signer = aapt.parent / "lib/apksigner.jar"
pending = build / "signed.apk"
call(java, "-jar", signer, "sign", "--ks", keystore, "--ks-key-alias", "spin",
     "--ks-pass", "env:SPIN_SIGN_PASSWORD", "--v4-signing-enabled", "false", "--out", pending, aligned, env=env)
call(java, "-jar", signer, "verify", "--verbose", pending)
call(aapt.with_name("zipalign.exe"), "-c", "-P", "16", "4", pending)
pending.replace(out)
call(aapt, "dump", "badging", out)
