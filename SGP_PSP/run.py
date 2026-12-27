"""Install and launch Stunt GP in PPSSPP or package it for a PSP."""
import argparse
from pathlib import Path
import shutil
import sys
import zipfile

from common import OUT, ROOT, TOOLS, run, save

BUILD = OUT/"play"
PBP = BUILD/"EBOOT.PBP"
MEMSTICK = ROOT/OUT/"memstick-play"
GAME = Path("PSP/GAME/SGPPLAY")
MUSIC = [Path(f"sound/Music/Track{i}.wav") for i in (*range(2, 13), 21, 22, 23)]


def resources():
    files = []
    for folder, ext in (("wads", ".wad"), ("meshdata", ".pmd")):
        directory = ROOT.parent/folder
        matches = sorted(p for p in directory.iterdir() if p.suffix.lower() == ext and p.is_file())
        if not matches:
            sys.exit(f"No {ext} files found in {directory}")
        files.extend(p.relative_to(ROOT.parent) for p in matches)
    files.extend(MUSIC)
    for path in [Path("wads/sfx.wad"), Path("wads/config.wad"), *MUSIC]:
        if not (ROOT.parent/path).is_file():
            sys.exit(f"Missing game data: {ROOT.parent/path}")
    return files


def install(files):
    game = MEMSTICK/GAME
    save(game/"mhz.txt", "333\n")
    shutil.copyfile(PBP, game/"EBOOT.PBP")
    for path in files:
        src = ROOT.parent/path
        dest = game/"retail"/path
        if (not dest.is_file() or dest.stat().st_size != src.stat().st_size
                or dest.stat().st_mtime_ns != src.stat().st_mtime_ns):
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dest)
    return game/"EBOOT.PBP"


def package(files):
    # Package original inputs only. Never copy a player's saves or network settings.
    dest = BUILD/"SGPPLAY.zip"
    with zipfile.ZipFile(dest, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        archive.write(PBP, GAME/"EBOOT.PBP")
        archive.writestr((GAME/"mhz.txt").as_posix(), "333\n")
        for path in files:
            archive.write(ROOT.parent/path, GAME/"retail"/path)
    with zipfile.ZipFile(dest) as archive:
        bad = archive.testzip()
        if bad:
            sys.exit(f"Package CRC check failed for {bad}")
    print(dest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["play"], default="play", nargs="?")
    parser.add_argument("--build", action="store_true", help="Update the build before installing or packaging")
    parser.add_argument("--package", action="store_true", help="Create SGPPLAY.zip instead of launching PPSSPP")
    parser.add_argument("--emulator", type=Path, default=TOOLS/"PPSSPP/PPSSPPWindows64.exe")
    args = parser.parse_args()
    emulator = args.emulator.resolve()
    if not args.package and not emulator.is_file():
        sys.exit(f"PPSSPP executable not found: {emulator}")
    files = resources()
    if args.build or not PBP.is_file():
        run(sys.executable, "-B", "build.py", args.mode)
    if args.package:
        package(files)
        return
    boot = install(files)
    run(emulator, "--pause-menu-exit", "--skip-logo", f"--memstick={MEMSTICK}", boot, cwd=emulator.parent)


if __name__ == "__main__":
    main()
