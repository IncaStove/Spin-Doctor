from pathlib import Path
from zipfile import ZipFile,ZIP_DEFLATED
from shutil import copyfile
from hashlib import sha256
root=Path(__file__).resolve().parents[1]
d=root/'dist/Recovery'
d.mkdir(parents=True,exist_ok=True)
folder=d/'SpinDoctor-Windows-x64'
folder.mkdir(exist_ok=True)
win={'SpinDoctor.exe':'build/SpinDoctor.exe','spin_dosbox.dll':'build/spin_dosbox.dll','LICENSE':'LICENSE','DOSBox-Pure-LICENSE.txt':'android-personal/dosbox-pure/LICENSE'}
def package(target,items):
 with ZipFile(target,'w',ZIP_DEFLATED) as z:
  for name,p in sorted(items.items()):z.write(root/p,name)
 with ZipFile(target) as z:
  assert z.testzip() is None and len(z.namelist())==len(items)
  for name,p in items.items():assert z.read(name)==(root/p).read_bytes()
for name,p in win.items():copyfile(root/p,folder/name)
package(d/'SpinDoctor-Windows-x64.zip',{folder.name+'/'+n:p for n,p in win.items()})
src={p:p for p in ['LICENSE','CMakeLists.txt','tools/build_restored.py','tools/build_core.py','tools/home_art.cpp','tools/icon_art.py','tools/release.py','android/bridge.cpp','android/java/org/spindoctor/desktop/CustomActivity.java','android/java/org/spindoctor/desktop/MenuTheme.java']}
for directory in ['src','tests','assets','android-personal/app','android-personal/dosbox-pure','android-personal/tools']:
 for p in (root/directory).rglob('*'):
  if not p.is_file() or set(p.parts)&{'__pycache__','.git','.build','.github'} or p.name in {'build.sh','make-game-asset.py'}:continue
  n=p.relative_to(root).as_posix()
  assert p.suffix.lower() not in {'.p12','.password','.jks','.apk','.zip','.exe','.dll','.so','.bin','.dosz','.iso','.spinrun','.key'}
  src[n]=p
src['android-personal/LICENSE']='android-personal/LICENSE'
package(d/'SpinDoctor-Source.zip',src)
with ZipFile(d/'SpinDoctor.apk') as z:
 assert z.testzip() is None
 assert z.read('assets/home.png')==(root/'assets/home.png').read_bytes()
 assert set(x for x in z.namelist() if x.endswith('.so'))=={'lib/arm64-v8a/lib'+x+'.so' for x in ['retro','spinrunner','spin_custom']}
 assert all(x in z.read('classes.dex') for x in (b'ClockHome',b'ClockWerxActivity',b'CustomActivity',b'Game editions',b'Ultimate Spin Doctor'))
 assert not any(x.endswith(('.zip','.dosz','.p12','.password','.iso')) for x in z.namelist())
for p in d.iterdir():
 if p.is_file():print(p.name,p.stat().st_size,sha256(p.read_bytes()).hexdigest())
