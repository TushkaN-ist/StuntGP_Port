"""PSPDEV setup and Vita source import. Run from a checkout next to SGP_Vita."""
import os
import sys
import hashlib
from pathlib import Path
import subprocess
import shutil

ROOT = Path(__file__).resolve().parent
os.chdir(ROOT)
VITA = ROOT.parent / "SGP_Vita" / "source"
OUT = Path("out")
OUT.mkdir(exist_ok=True)
TOOLS = ROOT / ".tools"
sdk = TOOLS / "pspdev"
if sys.platform == "win32" and (sdk / "bin/psp-g++.exe").is_file():
    os.environ.update(PATH=str(sdk / "bin") + os.pathsep + os.environ["PATH"],
                      PSPDEV="/pspdev", PSPSDK="/pspdev/psp/sdk", TMPDIR="/pspdev/tmp")
SDK = os.environ.get("PSPSDK", os.environ.get("PSPDEV", "/usr/local/pspdev") + "/psp/sdk")
FLAGS = ["-std=c++23", "-O3", "-G0", "-ffp-contract=off", "-fno-strict-aliasing",
         # This PSPDEV uses long for 32-bit words. Select the equally wide
         # int on ILP32 to match the engine's fixed-width overloads.
         "-U__INT32_TYPE__", "-U__UINT32_TYPE__",
         "-D__INT32_TYPE__=int", "-D__UINT32_TYPE__=unsigned",
         "-ffunction-sections", "-fdata-sections", "-D_PSP_FW_VERSION=600",
         "-DNOMINMAX", "-DSGN_MINGW_PORT=1", "-fmax-errors=6", "-I"+SDK+"/include",
         "-Isource/include", "-Isource/src", "-Iout", "-Isrc"]

def save(path, data):
    if isinstance(data, str):
        data = data.encode("utf-8")
    if not path.exists() or path.read_bytes() != data:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

def run(*cmd, **kw):
    return subprocess.run([str(x) for x in cmd], check=True, **kw)

def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()
