"""Export an independently buildable game tree without the PC exe, ROM or user profile."""
from pathlib import Path
import hashlib
import re
import zipfile

root = Path(__file__).resolve().parent
src = root / "source"
build = src / "manifest"
out = root / "out/Vita167"
out.mkdir(parents=True, exist_ok=True)
manifest = build / "vita_race.ninja"
rules = manifest.read_text(encoding="utf-8")
units = {(build/file).resolve() for file in re.findall(r"^build \S+\.o: cxx (.+)", rules, re.M)}
if not all(file.is_relative_to(src/"src") and file.suffix == ".cpp" for file in units):
    raise ValueError("Check build inputs")
files = units | {manifest, build/"vita_groups.txt", root/"README.md", root/"NETWORK.md", Path(__file__).resolve(),
                 root/"arm_build.py", root/"build.py", root/"grouped.py"}
for folder in [src/"include", src/"include-gl", src/"platform/vita/sce_sys"]:
    files.update(file for file in folder.rglob("*") if file.is_file())
files.update(file for file in (src/"src").rglob("*") if file.suffix in {".hpp",".h",".inl",".inc"})
for path in files:
    if not path.is_file() or not path.resolve().is_relative_to(root):
        raise FileNotFoundError(path)

relay = root.parent/"SGP_PSP/relay.py"
if not relay.exists():
    relay = root/"relay.py"
target = out/"SGP_Vita_Source.zip"
tmp = target.with_suffix(".tmp")
with zipfile.ZipFile(tmp,"w",zipfile.ZIP_DEFLATED,compresslevel=6) as z:
    z.write(relay,"SGP_Vita/relay.py")
    for path in sorted(files):
        z.write(path,"SGP_Vita/"+path.relative_to(root).as_posix())
with zipfile.ZipFile(tmp) as z:
    if z.testzip() or z.read("SGP_Vita/relay.py")!=relay.read_bytes() or any(z.read("SGP_Vita/"+p.relative_to(root).as_posix())!=p.read_bytes() for p in files):
        raise RuntimeError("Source archive validation failed")
tmp.replace(target)
print(len(units),"C++ files in manifest,",len(files)+1,"files total")
print("Verified",target.name,target.stat().st_size,"bytes")
with target.open("rb") as f:
    (out/"source.sha256").write_text(hashlib.file_digest(f,"sha256").hexdigest()+"  "+target.name+"\n")
