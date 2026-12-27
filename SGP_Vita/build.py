"""Build the ARM game with the local VitaSDK and the source manifest."""
from arm_build import build_arm
from pathlib import Path
import argparse
import hashlib
import os
import re
import subprocess
import zipfile

root = Path(__file__).resolve().parent
src = root / 'source'
out = root / 'out/Vita167'
build = src / 'build'
sdk = Path(os.environ.get('VITASDK', 'C:/vitasdk/vitasdk'))
os.environ.update(VITASDK=str(sdk), PATH=str(sdk/'bin')+os.pathsep+os.environ['PATH'])
parser = argparse.ArgumentParser()
parser.add_argument('--clean', action='store_true', help='recompile all game sources')
parser.add_argument('--individual', action='store_true', help='compile files separately without grouping')
parser.add_argument('--game-only', action='store_true')
parser.add_argument('--retail', type=Path, default=root.parent)
parser.add_argument('-j', type=int, default=4)
args = parser.parse_args()
retail = args.retail.resolve()
out.mkdir(parents=True,exist_ok=True)
build.mkdir(exist_ok=True)
os.chdir(build)
manifest = (src/'manifest/vita_race.ninja').read_text(encoding='utf8')
def run(*cmd):
    subprocess.run(cmd, check=True)

target = build_arm(manifest, sdk, args.j, args.clean, not args.individual)
run('arm-vita-eabi-strip','-g',target,'-o','game.elf')
run('vita-elf-create','game.elf','game.velf')
run('vita-make-fself','-s','game.velf','eboot.bin')
version = re.search(r'SGN_VITA_APP_VERSION "(\d\d\.\d\d)"',
                    (src/'include/sgn/vita_version.h').read_text()).group(1)
def config_for_vita(raw):
    # The source parser searches for a space after the equals sign.
    # Preserve CRLF, controls, sound, detail settings and clock correction.
    for key, value in [(b'GAMELOCATION',b'.'),(b'DISPLAY_BOOT_GFX',b'1'),
                       (b'DISPLAYRESWIDTH',b'640'),(b'DISPLAYRESHEIGHT',b'480'),
                       (b'DISPLAYRESDEPTH',b'32')]:
        raw, n = re.subn(rb'(?m)^(' + key + rb'[ \t]*=)[^\r\n]*',rb'\1 '+value,raw)
        if n!=1:
            raise ValueError(f'Expected a single {key!r} in GAME.CFG')
    return raw

checksums=[]
for kind,title in [('game','SGNP00042'), ('full','SGNP00041')]:
    if kind=='full' and args.game_only:
        break
    run('vita-mksfoex','-s','TITLE_ID='+title,'-s','APP_VER='+version,
        '-s','ATTRIBUTE=0x4','Stunt GP Classic','param.sfo')
    assets = ['-a','../platform/vita/sce_sys/icon0.png=sce_sys/icon0.png',
              '-a','../platform/vita/sce_sys/livearea=sce_sys/livearea']
    data = []
    if kind=='full':
        extensions = {'wads':'.wad','meshdata':'.pmd','game':'.cfg','graphics24':'.pc','sound/Music':'.wav'}
        for item in 'wads meshdata game graphics24 GAME.CFG detail.cfg language.cfg sound/Music'.split():
            path = retail/item
            if not path.exists():
                if item=='sound/Music': continue
                raise FileNotFoundError(path)
            if item in extensions:
                # Exclude backups, working files and any local extracts from release data.
                data.extend((file,item+'/'+file.relative_to(path).as_posix()) for file in sorted(path.rglob('*'))
                            if file.is_file() and file.suffix.lower()==extensions[item])
            else:
                data.append((path,item))
    vpk = out/('SGP_Vita_'+kind+'.vpk')
    temp = vpk.with_suffix('.tmp.vpk')
    run('vita-pack-vpk','-s','param.sfo','-b','eboot.bin',*assets,str(temp))
    if data:
        with zipfile.ZipFile(temp,'a',zipfile.ZIP_DEFLATED,compresslevel=5) as z:
            for path, name in data:
                if name == 'GAME.CFG':
                    z.writestr(name,config_for_vita(path.read_bytes()))
                else:
                    z.write(path,name)
    with zipfile.ZipFile(temp) as z:
        if z.testzip() or z.read('eboot.bin') != Path('eboot.bin').read_bytes():
            raise RuntimeError('invalid package')
        if kind == 'full':
            if not { 'wads/boot.wad','wads/loading.wad','GAME.CFG' }.issubset(z.namelist()):
                raise ValueError('Missing startup resources')
            for path, name in data:
                original = path.read_bytes()
                if z.read(name) != (config_for_vita(original) if name=='GAME.CFG' else original):
                    raise ValueError('Packaged file mismatch: '+name)
        print(title,len(z.namelist()),'files',temp.stat().st_size,'bytes',flush=True)
    temp.replace(vpk)
    with vpk.open('rb') as f:
        checksums.append(hashlib.file_digest(f,'sha256').hexdigest()+'  '+vpk.name)
(out/'game.sha256').write_text(checksums[0]+'\n')
if not args.game_only:
    (out/'SHA256.txt').write_text('\n'.join(checksums)+'\n')

# Reuse the same protocol server as the PSP port. Standalone source
# packages carry a copy beside this script for builds outside the tree.
relay = root.parent / "SGP_PSP" / "relay.py"
if not relay.exists():
    relay = root / "relay.py"
if relay.is_file():
    (out/"relay.py").write_bytes(relay.read_bytes())
if (root/"NETWORK.md").is_file():
    (out/"NETWORK.md").write_bytes((root/"NETWORK.md").read_bytes())
