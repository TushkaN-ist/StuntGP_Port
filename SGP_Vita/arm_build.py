"""Compile all game code from C++ using the VitaSDK toolchain.

The old Ninja manifest lists some translation units twice. Keep both
archives and the original link order, compiling each unique source once.
"""
import hashlib
import os
import re
import subprocess
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from time import monotonic


def build_arm(manifest, sdk, jobs, clean=False, grouped=False):
    started = monotonic()
    manifest = manifest.replace("vita_obj/", "classic_obj/").replace("vita_lib/", "classic_lib/")
    compile_rule, _, link_rule = re.findall(r"^  command = (.+)", manifest, re.M)
    objs = re.findall(r"^build (\S+\.o): cxx (.+)", manifest, re.M)
    archives = re.findall(r"^build (\S+\.a): ar (.+)", manifest, re.M)
    target, libs = re.search(r"^build (\S+): link (.+)", manifest, re.M).groups()
    objdir = Path("classic_obj")
    objdir.mkdir(exist_ok=True)
    Path("classic_lib").mkdir(exist_ok=True)
    first, alias = {}, {}
    for obj, source in objs:
        path = Path(source).as_posix()
        if not Path(path).is_file():
            raise FileNotFoundError(path)
        alias[obj] = first.setdefault(path, obj)
    cmd = compile_rule.split()
    common = cmd[:cmd.index("-MMD")] + ["-mtune=cortex-a9", "-ffunction-sections", "-fdata-sections"]
    compiler = subprocess.check_output([common[0], "--version"])
    identity = hashlib.sha256(compiler + str(sdk).encode() + str(common).encode()).hexdigest()

    def stale(obj):
        dep, stamp = Path(str(obj)+".d"), Path(str(obj)+".key")
        if clean or not obj.exists() or not dep.exists() or not stamp.exists() or stamp.read_text() != identity:
            return True
        when = obj.stat().st_mtime_ns
        paths = dep.read_text().replace("\\\n", " ").split(":", 1)[1].split()
        try:
            return not paths or any(Path(p).stat().st_mtime_ns > when for p in paths)
        except FileNotFoundError:
            return True

    def compile_unit(path, output, batch=False):
        obj = Path(output)
        if not stale(obj):
            return False
        tmp = str(obj)+".tmp"
        invocation = [*common, "-c", "-MMD", "-MF", tmp+".d", path, "-o", tmp]
        if batch:
            with open(tmp+".log","w") as log:
                subprocess.run([*invocation, "-fmax-errors=3"], check=True, stderr=log)
        else:
            subprocess.run(invocation, check=True)
        Path(tmp).replace(obj)
        Path(tmp+".d").replace(str(obj)+".d")
        Path(str(obj)+".key").write_text(identity)
        return True

    print(f"ARMv7 hard-float, {len(first)} C++ units, {len(archives)} libraries, jobs={jobs}", flush=True)
    compiled = 0
    if grouped:
        from grouped import groups, compile_group
        batches = sorted(groups(first), key=len, reverse=True)
        print(f"Initial batches: {len(batches)}", flush=True)
        outputs, done = {}, 0
        with ThreadPoolExecutor(max_workers=jobs) as pool:
            tasks = [pool.submit(compile_group, b, compile_unit, first, objdir) for b in batches]
            for task in as_completed(tasks):
                for obj, members, changed in task.result():
                    for path in members:
                        outputs[path] = obj
                    done += len(members)
                    compiled += len(members)*int(changed)
                    if changed:
                        print(f"[{done}/{len(first)}] {monotonic()-started:.1f}s {obj}", flush=True)
        sequence = list(dict.fromkeys(outputs[path] for path in first))
        priority = "classic_obj/pthread_stubs_first.o"
        sequence.remove(priority)
        lib = Path("classic_lib/game.a")
        signature = lib.with_suffix(".members")
        if (compiled or not lib.exists() or not signature.exists()
                or signature.read_text() != "\n".join(sequence)
                or any(Path(p).stat().st_mtime_ns > lib.stat().st_mtime_ns for p in sequence)):
            tmp = lib.with_suffix(".tmp")
            tmp.unlink(missing_ok=True)
            for begin in range(0,len(sequence),70):
                subprocess.run(["arm-vita-eabi-ar", "rcs", tmp, *sequence[begin:begin+70]], check=True)
            tmp.replace(lib)
            signature.write_text("\n".join(sequence))
        Path("vita_link.rsp").write_text(f"{priority} {lib.as_posix()}")
        print(f"Grouped: compiled {compiled} of {done} files, linking {len(sequence)+1} objects",flush=True)
        subprocess.run(link_rule.replace("$in", "-Wl,--gc-sections @vita_link.rsp").replace("$out", target).split(),check=True)
        return target
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        batch = {pool.submit(compile_unit, p, obj): p for p, obj in first.items()}
        failed = []
        for i, future in enumerate(as_completed(batch), 1):
            try:
                if future.result():
                    compiled += 1
                    print(f"[{i}/{len(first)}] {monotonic()-started:.1f}s CXX {batch[future]}", flush=True)
            except subprocess.CalledProcessError:
                failed.append(batch[future])
        if failed:
            raise RuntimeError(f"Compilation errors in {failed}")
    print("Compiled", compiled, "of", len(first), "unique translation units", flush=True)

    def pack(entry):
        name, members = entry
        path = Path(name)
        files = [alias[obj] for obj in members.split()]
        signature = Path(name+".members")
        if (not clean and path.exists() and signature.exists() and signature.read_text() == "\n".join(files)
                and all(Path(f).stat().st_mtime_ns <= path.stat().st_mtime_ns for f in files)):
            return
        tmp = Path(name+".tmp")
        tmp.unlink(missing_ok=True)
        subprocess.run(["arm-vita-eabi-ar", "rcs", tmp, *files], check=True)
        tmp.replace(path)
        signature.write_text("\n".join(files))

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        list(pool.map(pack, archives))
    Path("vita_link.rsp").write_text(" ".join(alias.get(f, f) for f in libs.split()))
    print("LINK", target, flush=True)
    subprocess.run(link_rule.replace("$in", "@vita_link.rsp").replace("$out", target).split(), check=True)
    return target


if __name__ == "__main__":
    import argparse
    cli = argparse.ArgumentParser()
    cli.add_argument("-j", type=int, default=4)
    cli.add_argument("--clean", action="store_true")
    cli.add_argument("--grouped", action="store_true")
    args = cli.parse_args()
    sdk = Path(os.environ.get("VITASDK", "C:/vitasdk/vitasdk")).resolve()
    os.environ.update(VITASDK=str(sdk), PATH=str(sdk/"bin")+os.pathsep+os.environ["PATH"])
    src = Path(__file__).resolve().parent / "source"
    (src / "build").mkdir(exist_ok=True)
    os.chdir(src / "build")
    build_arm((src / "manifest/vita_race.ninja").read_text(encoding="utf-8"), sdk, args.j, args.clean, args.grouped)
