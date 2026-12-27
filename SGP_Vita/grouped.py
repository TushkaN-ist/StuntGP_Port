"""Batch ordinary implementation files, retaining standalone platform seams."""
from pathlib import Path
from hashlib import sha256
import re
import subprocess


def groups(paths):
    # Keep compiler-tested combinations stable even when the size of one
    # source file changes. Fall back to partitioning for a new manifest.
    saved = Path(__file__).resolve().parent / "source/manifest/vita_groups.txt"
    if saved.is_file():
        prior = [line.split() for line in saved.read_text().splitlines() if line.strip()]
        members = [p for group in prior for p in group]
        if len(members) == len(paths) and set(members) == set(paths):
            yield from prior
            return
    # Keep compiler-specific units separate. Do not mix macros, internal
    # overloads or namespace-local types of the same name in one batch.
    batches = []
    for path in paths:
        body = Path(path).read_text(encoding="utf-8-sig")
        if ("/gl/" in path or "vita_" in path or path.endswith(("assets.cpp", "source_vehicle_clone.cpp")) or
                re.search(r"^#\s*(define|undef)\s+", body, re.M)):
            yield [path]
            continue
        names = set(re.findall(r"^(?:struct|class|enum(?: class)?|constexpr \w+|static \w+)\s+(\w+)", body, re.M))
        names.update(re.findall(r"^\w+[\w:<>, &*]*\s+(\w+)\s*\(", body, re.M))
        names.update(re.findall(r"^using\s+(\w+)\s*=", body, re.M))
        names -= {"W", "Word", "Dword", "U32", "S32"}
        for batch in batches:
            if len(batch[0]) < 12 and len(body)+batch[2] <= 105000 and not names.intersection(batch[1]):
                batch[0].append(path)
                batch[1].update(names)
                batch[2] += len(body)
                break
        else:
            batches.append([[path], names, len(body)])
    for files, _, _ in batches:
        yield files


def compile_group(files, compile_unit, first, objdir):
    if len(files) == 1:
        path = files[0]
        obj = first[path]
        return [(obj, files, compile_unit(path, obj))]
    text = "".join(f'#include "../{p}"\n' for p in files)
    key = sha256(text.encode()).hexdigest()[:20]
    source = objdir / ("batch_"+key+".cpp")
    obj = source.with_suffix(".o").as_posix()
    retry = source.with_suffix(".split")
    if not source.exists() or source.read_text() != text:
        source.write_text(text)
    if not retry.exists():
        try:
            return [(obj, files, compile_unit(source.as_posix(), obj, True))]
        except subprocess.CalledProcessError:
            # The compiler can find additional conflicts in included files.
            # Split the batch, leaving the C++ sources untouched.
            retry.touch()
    mid = len(files)//2
    return (compile_group(files[:mid], compile_unit, first, objdir) +
            compile_group(files[mid:], compile_unit, first, objdir))
