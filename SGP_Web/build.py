from pathlib import Path
from concurrent.futures import ThreadPoolExecutor,as_completed
from importlib import import_module
import argparse,os,sys,subprocess,re,hashlib,shutil,zipfile
ROOT=Path(__file__).resolve().parent
os.chdir(ROOT)
VITA=ROOT.parent/'SGP_Vita/source'
SDK=Path(os.environ.get("EMSDK",ROOT.parent/"tools/emsdk"))
CXX=SDK/"upstream/emscripten"/("em++.exe" if os.name=="nt" else "em++")
STAGE=Path("build/source")
OBJ=Path("build/obj")
SITE=Path("out/site")
FLAGS=["-O2","-std=c++23","-fexceptions","-ffp-contract=off","-fno-strict-aliasing","-fno-delete-null-pointer-checks",
       "-DSGN_GL_RUNTIME=1","-DSGN_MINGW_PORT=1","-DSGN_GL_ES=1","-D__VITA__","-DNOMINMAX","-fvisibility=hidden",
       "-Igraphics","-Icontrols","-Iaudio","-Iinclude",*["-I"+(STAGE/s).as_posix() for s in ("include-gl","include","src","src/gl")]]
SKIP={"vita_pthread_stubs.cpp","vita_vertex_worker.cpp","gl_context_vita.cpp","gl_api.cpp","main_vita.cpp"}
def write(p,data):
    if isinstance(data,str): data=data.encode("utf-8")
    if not p.exists() or p.read_bytes()!=data:
        p.parent.mkdir(parents=True,exist_ok=True)
        p.write_bytes(data)

def transform(path,text):
    if path.name=="retail_pause_toggle.cpp":
        # SGPN consumes Start continuously for one second. A local pause
        # would stall the session and switch the touch controls to menu mode.
        anchor="    if (static_cast<const volatile std::uint32_t &>(world.scene) != 1)"
        assert text.count(anchor)==1
        text='#include "vita_net.hpp"\n'+text.replace(anchor,
            "    if (sgpplay::net::active()) return;\n"+anchor)
    # Feed the existing initials editor its normal character event. Letters
    # also used for driving and shortcuts are reserved only on this page.
    if path.name=="source_menu_navigation_binding.cpp":
        anchor="        source_word(f, 0x5ff4b0) = 0;\n    }"
        assert text.count(anchor)==1
        text=text.replace(anchor,anchor+"""
    const bool initials = page && frontend_page_words::page_word(f,page,16)==0x454460;
    static bool was_initials = false;
    if (initials != was_initials) {
        EM_ASM({Module['nameEntry'](!!$0);}, int(initials));
        was_initials=initials;
    }
    if (initials && !source_word(f, 0x5ff464))
        character=EM_ASM_INT({return Module['characters'].shift()||0;});
""")
    # WebAssembly checks exact call signatures, including the result type.
    if path.name=="vita_asm_aliases.cpp":
        text=text.replace('void sgn_source_uv_first_4258de(', 'std::uint32_t sgn_source_uv_first_4258de(')
        text=text.replace('    sgn_source_uv_first_4258de_port(table, vita_arg1, out);',
                          '''    std::uint32_t kind;
    __builtin_memcpy(&kind, vita_arg1, sizeof(kind));
    sgn_source_uv_first_4258de_port(table, vita_arg1, out);
    return kind;''')
    if path.name=="vita_ring_bridge.cpp":
        text=text.replace('screen_head_41ee41_port(const std::uint64_t *)','screen_head_41ee41_port(const std::uint64_t *, std::uint32_t *)')
        text=text.replace('screen_head_41ee41_port(static_cast<const std::uint64_t *>(inputs));',
                          'screen_head_41ee41_port(static_cast<const std::uint64_t *>(inputs), nullptr);')
    if path.name=="retail_world_spatial_producer.cpp":
        text=text.replace("#if defined(__VITA__)","#if defined(__ARM_NEON)")
    if path.name=="vita_game_menu.cpp":
        text=text.replace("unsigned(mallinfo().uordblks)","unsigned(emscripten_get_heap_size())")
        text=text.replace("scene=%u heap_used=", "scene=%u wasm_memory=")
        text='#include <emscripten/heap.h>\n'+text
        text=text.replace("      previous_scene_ = world.scene_mode;", """      EM_ASM({Module['inRace'](!!$0);}, int(world.scene_mode==1));
      previous_scene_ = world.scene_mode;""")
        a=text.index("  classic.original_4x3")
        b=text.index("  host_graphics::set(classic);",a)
        text=text[:a]+"""  classic.original_4x3 = false;
  classic.texture_filter = host_graphics::TextureFilter::anisotropic;
  classic.anisotropy = 16;
  classic.msaa_samples = 4;
  classic.generate_mipmaps = true;
  classic.high_precision_textures = true;
  classic.texture_edge_fix = true;
  classic.sharp_hud = true;
  classic.interpolation = false;
  classic.vsync = false;
"""+text[b:]
    return text

def stage():
    patches=[transform]
    for folder in ("graphics","audio","controls"):
        patches.append(import_module(folder+".patch").transform)
    patches.append(import_module("controls.pointer").transform)
    for sub in ("src","include","include-gl"):
        for p in (VITA/sub).rglob("*"):
            if p.suffix not in (".h",".hpp",".inc",".cpp",".inl"):continue
            rel=p.relative_to(VITA)
            t=p.read_text(encoding="utf-8-sig")
            for patch in patches:t=patch(rel,t)
            write(STAGE/rel,t)
    units=[]
    for i,line in enumerate((VITA/"manifest/vita_groups.txt").read_text().splitlines()):
        paths=[Path(name.removeprefix("../")) for name in line.split() if Path(name).name not in SKIP]
        if not paths:continue
        if len(paths)==1: units.append(STAGE/paths[0]);continue
        unit=STAGE/f"group{i:03}.cpp"
        write(unit,''.join(f'#include "{name.as_posix()}"\n' for name in paths))
        units.append(unit)
    return units + [Path(p) for p in ("main.cpp","graphics/webgl.cpp","controls/pad.cpp")]

def compile_all(units,args):
    version=subprocess.check_output([CXX,"--version"])
    key=hashlib.sha256(version+repr((FLAGS,str(CXX))).encode()).hexdigest()
    print(version.decode().splitlines()[0],len(units),"units",flush=True)
    OBJ.mkdir(exist_ok=True,parents=True)
    pch=OBJ/"prefix.pch"
    def compile_one(src,header=False):
        obj=pch if header else OBJ/(src.parent.name+"_"+src.stem+".o")
        dep,tag=obj.with_suffix(".d"),obj.with_suffix(".key")
        if not args.clean and obj.exists() and dep.exists() and tag.exists() and tag.read_text()==key:
            files=dep.read_text().replace("\\\n"," ").split(":",1)[1].split()
            if not header:files.append(pch)
            when=obj.stat().st_mtime_ns
            if files and all(Path(f).is_file() and Path(f).stat().st_mtime_ns<=when for f in files):return obj,False
        tag.unlink(missing_ok=True)
        extra=["-x","c++-header"] if header else ["-include-pch",pch]
        cmd=[CXX,*FLAGS,*extra,"-MMD","-MF",dep,"-c",src,"-o",obj]
        result=subprocess.run(cmd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
        write(obj.with_suffix(".log"),result.stdout)
        if result.returncode:
            print("FAIL",src,*[s[:200] for s in result.stdout.decode(errors="replace").splitlines() if "error:" in s][:3],flush=True)
            return None,False
        write(tag,key)
        return obj,True
    if not compile_one(Path("prefix.hpp"),True)[0]:sys.exit("PCH failed")
    with ThreadPoolExecutor(args.jobs) as pool:
        tasks=[pool.submit(compile_one,src) for src in units]
        for i,_ in enumerate(as_completed(tasks),1):
            if not i%15:print(i,"/",len(tasks),flush=True)
    results=[t.result() for t in tasks]
    if any(not obj for obj,_ in results):sys.exit("Compilation failed. See build/obj/*.log")
    print("Compiled",sum(changed for _,changed in results),flush=True)
    write(Path("build/objects.rsp"),"\n".join("../../"+o.as_posix() for o,_ in results))

def assets():
    # Mirror the full Vita manifest. Keep the logical UI at 640x480, independent
    # of the physical WebGL framebuffer. The browser streams WAVs separately.
    retail=Path("build/retail")
    expected=set()
    def copy(src,dst):
        if not src.is_file():raise FileNotFoundError(src)
        expected.add(dst)
        if not dst.exists() or dst.stat().st_mtime_ns!=src.stat().st_mtime_ns or dst.stat().st_size!=src.stat().st_size:
            dst.parent.mkdir(parents=True,exist_ok=True)
            shutil.copy2(src,dst)
    for folder,suffix in (("wads",".wad"),("meshdata",".pmd"),("game",".cfg"),("graphics24",".pc"),("sound/Music",".wav")):
        base=ROOT.parent/folder
        files=[f for f in base.rglob("*") if f.is_file() and f.suffix.lower()==suffix]
        if not files and suffix!=".wav": raise FileNotFoundError(base)
        for src in files:
            copy(src,(SITE/"music" if suffix==".wav" else retail/folder)/src.relative_to(base))
    for file in ("detail.cfg","language.cfg"):
        copy(ROOT.parent/file,retail/file)
    cfg=(ROOT.parent/"GAME.CFG").read_bytes()
    for key,value in [(b"GAMELOCATION",b"."),(b"DISPLAY_BOOT_GFX",b"1"),(b"DISPLAYRESWIDTH",b"640"),
                      (b"DISPLAYRESHEIGHT",b"480"),(b"DISPLAYRESDEPTH",b"32")]:
        cfg,n=re.subn(rb"(?m)^("+key+rb"[ \t]*=)[^\r\n]*",rb"\1 "+value,cfg)
        if n!=1: raise ValueError(key)
    write(retail/"GAME.CFG",cfg)
    expected.add(retail/"GAME.CFG")
    for folder in (retail,SITE/"music"):
        for f in folder.rglob("*"):
            if f.is_file() and f not in expected: f.unlink()
    shell()

def shell():
    for name in ("input.js","input.css","index.html"):
        write(SITE/name,Path(name).read_bytes())

def link():
    assets()
    temp=Path("build/link")
    temp.mkdir(exist_ok=True,parents=True)
    print("Linking WebAssembly",flush=True)
    subprocess.run([CXX,"@../../build/objects.rsp","-O2","-fexceptions","-sENVIRONMENT=web",
                    "-sMIN_WEBGL_VERSION=2","-sMAX_WEBGL_VERSION=2","-sASYNCIFY","-sASYNCIFY_STACK_SIZE=8388608",
                    "-sSTACK_SIZE=16777216","-sALLOW_MEMORY_GROWTH=1","-sINITIAL_MEMORY=268435456",
                    "-sCASE_INSENSITIVE_FS=1","-lidbfs.js","--pre-js","../../audio/audio.js",
                    "--pre-js","../../browser.js","--preload-file","../../build/retail@/app0:",
                    "-o","game.js"],cwd=temp,check=True)
    for file in ("game.data","game.wasm","game.js"):
        (temp/file).replace(SITE/file)

def package():
    version=re.search(r'SGN_VITA_APP_VERSION "(\d\d\.\d\d)"',(VITA/"include/sgn/vita_version.h").read_text()).group(1)
    output=Path(f"out/SGP_Web_Vita_{version}.zip")
    with zipfile.ZipFile(output,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=5) as z:
        for path in ("serve.py","Play.cmd","README.md","../SGP_PSP/relay.py"):z.write(path,Path(path).name)
        for path in ("game.js","game.data","game.wasm","index.html","input.js","input.css"):z.write(SITE/path,"site/"+path)
        for src in sorted((SITE/"music").rglob("*.wav")):z.write(src,src.relative_to("out"))
    with zipfile.ZipFile(output) as z:
        if bad:=z.testzip():raise RuntimeError(bad)
    with output.open("rb") as stream:
        write(Path("out/SHA256.txt"),hashlib.file_digest(stream,"sha256").hexdigest()+"  "+output.name+"\n")
    print(output,output.stat().st_size)

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("-j","--jobs",type=int,default=8)
    parser.add_argument("--clean",action="store_true")
    parser.add_argument("--stage",action="store_true")
    parser.add_argument("--objects",action="store_true")
    parser.add_argument("--package",action="store_true")
    args=parser.parse_args()
    units=stage()
    if not args.stage:
        compile_all(units,args)
        if not args.objects:
            link()
            if args.package:package()
