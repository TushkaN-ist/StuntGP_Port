"""Build the PSP race, then create an unencrypted homebrew PRX and EBOOT.PBP."""
from common import *
import argparse
import struct
from concurrent.futures import ThreadPoolExecutor, as_completed

parser = argparse.ArgumentParser()
parser.add_argument("mode", choices=["play"], default="play", nargs="?")
parser.add_argument("-j", type=int, default=5)
parser.add_argument("--clean", action="store_true")
parser.add_argument("--objects", action="store_true")
OPTIMIZATIONS = ("ai","contact","angles","tick")
parser.add_argument("--kernels",nargs="*",choices=OPTIMIZATIONS,default=OPTIMIZATIONS,
                    help="Optimizations for play mode. An empty list selects the scalar baseline.")
args = parser.parse_args()
mode = args.mode
objdir = OUT/"obj"
objdir.mkdir(exist_ok=True)
dest = OUT/mode
dest.mkdir(exist_ok=True)
compiler = subprocess.check_output(["psp-g++", "--version"])
key = hashlib.sha256(compiler + str(FLAGS).encode()).hexdigest()
print(compiler.splitlines()[0].decode(), mode, flush=True)

def compile_one(src, obj, pch=False):
    flags = list(FLAGS)
    if pch:
        flags.extend(["-x", "c++-header"])
    elif src.as_posix() != "src/main.cpp":
        flags.extend(["-include", "prefix.hpp", "-Winvalid-pch"])
    deps = obj.with_suffix(".d")
    tag = obj.with_suffix(".stamp")
    identity = key + str(flags)
    if obj.exists() and deps.exists() and tag.exists() and not args.clean and tag.read_text() == identity:
        files = deps.read_text().replace("\\\n", " ").split(":",1)[1].split()
        if sys.platform=="win32" and (sdk/"bin/psp-g++.exe").exists():
            files=[str(sdk/f[8:]) if f.startswith("/pspdev/") else f for f in files]
        if not pch and src.as_posix() != "src/main.cpp":
            files.append("out/prefix.hpp.gch")
        if all(Path(f).exists() and Path(f).stat().st_mtime_ns <= obj.stat().st_mtime_ns for f in files):
            return False
    tag.unlink(missing_ok=True)
    log = obj.with_suffix(".log")
    with log.open("w") as stream:
        r = subprocess.run(["psp-g++",*flags,"-MMD","-MF",deps.as_posix(),"-c",src.as_posix(),
                            "-o",obj.as_posix()],stderr=stream,stdout=stream)
    if r.returncode:
        print("FAILED", src, log, flush=True)
        for line in log.read_text(errors="replace").splitlines():
            if "error:" in line:
                print(line[:200], flush=True)
        return None
    save(tag, identity)
    return True

def game_sources():
    requested = set(Path("race/sources.txt").read_text().split())
    for line in Path("race/groups.txt").read_text().splitlines():
        # Keep the group order stable across incremental builds.
        members = [name for name in line.split() if name in requested]
        if members:
            requested.difference_update(members)
            yield members
    for name in sorted(requested):
        yield [name]

pairs = []
if compile_one(Path("src/prefix.hpp"), OUT/"prefix.hpp.gch", True) is None:
    sys.exit("PSP headers failed")
from race.fp32 import generate, prepare_math
prepare_math()
for group in game_sources():
    sources = [Path("source/src") / name for name in group]
    sources = [generate(src, audio=True, kernels=args.kernels) for src in sources]
    if len(sources) == 1:
        src = sources[0]
    else:
        body = "".join(f'#include "../../{path.as_posix()}"\n' for path in sources)
        src = objdir / ("group_"+hashlib.sha256(body.encode()).hexdigest()[:12]+".cpp")
        save(src,body)
    prefix = "fp32_" if src.parent == OUT/"fp32-src" else ""
    pairs.append((src, objdir/(prefix+src.stem+".o")))
for directory, prefix in (("race", ""), ("gu", "gu_"), ("play", "play_")):
    for src in sorted(Path(directory).glob("*.cpp")):
        pairs.append((src, dest/(prefix+src.stem+".o")))
if not args.objects:
    pairs.append((Path("src/main.cpp"), dest/"main.o"))
objects = [obj.as_posix() for _,obj in pairs]

with ThreadPoolExecutor(max_workers=args.j) as pool:
    jobs = {pool.submit(compile_one,src,obj):src for src,obj in pairs}
    failures = 0
    for i,job in enumerate(as_completed(jobs),1):
        changed = job.result()
        if changed is None:
            failures += 1
        elif changed:
            print(f"{i}/{len(pairs)}", jobs[job],flush=True)
if failures:
    sys.exit(f"Errors in {failures} translation units")
if args.objects:
    sys.exit(0)

elf = (dest/"sgp.elf").as_posix()
prx = (dest/"sgp.prx").as_posix()
sfo = (dest/"PARAM.SFO").as_posix()
pbp = (dest/"EBOOT.PBP").as_posix()
save(dest/"objects.rsp","\n".join(objects))
lib = SDK+"/lib"
run("psp-g++","-G0","-L"+lib,"-specs="+lib+"/prxspecs","-Wl,-q,-T"+lib+"/linkfile.prx",
    "-Wl,-zmax-page-size=128,--gc-sections,-u,__library_exports",
    "-Wl,-Map="+(dest/"sgp.map").as_posix(),"@"+(dest/"objects.rsp").as_posix(),
    lib+"/prxexports.o","-lpsppower","-lpspdebug","-lpspgu","-lpspdisplay","-lpspge","-lpspctrl",
    "-lpspaudio","-lpspnet_adhoc","-lpspnet_adhocctl","-lpspnet","-lpspnet_apctl","-latomic","-lm","-o",elf)
run("psp-fixup-imports",elf)
run("psp-size",elf)
run("psp-prxgen",elf,prx)
run("mksfoex","-d","MEMSIZE=1","Stunt GP",sfo)
art = ["xmb/ICON0.PNG", "NULL", "NULL", "xmb/PIC1.PNG", "NULL"]
run("pack-pbp",pbp,sfo,*art,prx,"NULL")
# Check the final shell resources, including the slot indices. PPSSPP
# can boot a PRX even when the XMB graphics are missing or misplaced.
data=Path(pbp).read_bytes()
offsets=struct.unpack_from("<8I",data,8)
for slot,w,h in [(1,144,80),(4,480,272)]:
    image=data[offsets[slot]:offsets[slot+1]]
    if (image!=Path(art[slot-1]).read_bytes() or
            not image.startswith(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR") or
            struct.unpack_from(">IIBBBBB",image,16)!=(w,h,8,6,0,0,0)):
        sys.exit(f"Invalid PSP shell artwork in {art[slot-1]}")
save(dest/"SHA256.txt",digest(pbp)+"  EBOOT.PBP\n")
print(pbp,digest(pbp))
