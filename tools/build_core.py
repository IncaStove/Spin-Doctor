from pathlib import Path
import subprocess,concurrent.futures,os
root=Path(__file__).resolve().parents[1]
build=root/'build/personal'
lib=build/'libretro.so'
build.mkdir(parents=True,exist_ok=True)
import sys
clang=next(Path(sys.argv[1]).glob('ndk/*/toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe'))
core=root/'android-personal/dosbox-pure'
flags=[clang,'--target=aarch64-linux-android26']
def compile_one(f):
 o=build/(str(f).replace(os.sep,'_')+'.o')
 if not o.exists() or o.stat().st_mtime<f.stat().st_mtime:
  subprocess.run(flags+['-c',f,'-o',o]+ '-std=c++11 -O2 -DNDEBUG -fPIC -fomit-frame-pointer -fexceptions -w -fvisibility=hidden -ffunction-sections -fdata-sections -pthread -D__LIBRETRO__ -Iinclude'.split(),check=True)
 return o
os.chdir(core)
with concurrent.futures.ThreadPoolExecutor(8) as pool:
 objs=list(pool.map(compile_one,[f for p in ['*.cpp','src/*.cpp','src/*/*.cpp','src/*/*/*.cpp'] for f in Path('.').glob(p)]))
(build/'link.rsp').write_text(' '.join(o.name for o in objs))
subprocess.run(flags+['-shared','-static-libstdc++','-Wl,-soname,libretro.so,-z,max-page-size=16384,--strip-all,--no-undefined','@link.rsp','-llog','-o',lib],cwd=build,check=True)
