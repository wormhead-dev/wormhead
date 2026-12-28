# SPDX-License-Identifier: GPL-3.0-or-later
"""Packs a built wormhead into a release archive (.github/workflows/release.yml).

The archive holds one folder, named as the archive is:

    wormhead-<version>-<platform>/
        wormhead or wormhead.exe
        fonts/ and pages/, as the build copied them beside the executable
        LICENSE, NOTICE.md, TRADEMARK.md
        third-party/, the licence of each library built into the executable

Run it from the repository's root after a Release build of the `wormhead`
target:

    python3 scripts/package_release.py --app-dir build/linux-clang/code/app/core/Release \\
        --deps-dir build/linux-clang/_deps --platform linux-x64 --out dist

The version in the archive's name is the one the executable was built with,
as `wormhead --version` prints it. --tag v1.2.3 also checks that the tag
names that version, and stops before packing anything if it doesn't. The
archive is a .zip for a Windows platform and a .tar.gz for the others. It
prints the archive's path.
"""

import argparse
import pathlib
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent

# The repository's own notices.
NOTICES = ("LICENSE", "NOTICE.md", "TRADEMARK.md")

# What the build copies beside the executable (code/app/core/CMakeLists.txt,
# wh_app_files).
APP_FOLDERS = ("fonts", "pages")

# Each library built into the executable: its folder under the dependencies'
# folder (CPM's <name>-src), the licence files in it, and the name each is
# packed as. Catch2 and CPM.cmake are only for building and testing.
LICENCES = (
    ("sdl3-src", "LICENSE.txt", "SDL3-LICENSE.txt"),
    ("sdl3_image-src", "LICENSE.txt", "SDL3_image-LICENSE.txt"),
    ("rmlui-src", "LICENSE.txt", "RmlUi-LICENSE.txt"),
    ("freetype-src", "LICENSE.TXT", "FreeType-LICENSE.txt"),
    ("freetype-src", "docs/FTL.TXT", "FreeType-FTL.txt"),
    ("spdlog-src", "LICENSE", "spdlog-LICENSE.txt"),
    ("tomlplusplus-src", "LICENSE", "tomlplusplus-LICENSE.txt"),
    ("cxxopts-src", "LICENSE", "cxxopts-LICENSE.txt"),
    ("curl-src", "COPYING", "curl-LICENSE.txt"),
    ("cpr-src", "LICENSE", "cpr-LICENSE.txt"),
    ("simdjson-src", "LICENSE", "simdjson-LICENSE.txt"),
    ("simdjson-src", "LICENSE-MIT", "simdjson-LICENSE-MIT.txt"),
    ("zlib-src", "LICENSE", "zlib-LICENSE.txt"),
    # Parts of those libraries under licences of their own, built in too.
    ("sdl3-src", "src/video/yuv2rgb/LICENSE", "SDL3-yuv2rgb-LICENSE.txt"),
    ("sdl3-src", "src/hidapi/LICENSE.txt", "SDL3-hidapi-LICENSE.txt"),
    ("sdl3-src", "src/hidapi/LICENSE-bsd.txt", "SDL3-hidapi-LICENSE-bsd.txt"),
    ("rmlui-src", "Include/RmlUi/Core/Containers/LICENSE.txt", "RmlUi-containers-LICENSE.txt"),
    ("freetype-src", "src/bdf/README", "FreeType-bdf-README.txt"),
    ("freetype-src", "src/pcf/README", "FreeType-pcf-README.txt"),
)

# SDL_image decodes PNG and the other formats with its copy of stb_image,
# whose licence is the last part of the header itself.
STB_IMAGE = ("sdl3_image-src", "src/stb_image.h", "stb_image-LICENSE.txt")
STB_LICENCE_START = "This software is available under 2 licenses"
STB_LICENCE_END = "-" * 78

# Parts of simdjson that keep their notice in a comment of one of its sources:
# the source, the name the notice is packed as, and what the notice's first
# and last lines hold.
SOURCE_NOTICES = (
    (
        "simdjson-src",
        "src/internal/isadetection.h",
        "simdjson-isadetection-LICENSE.txt",
        "Copyright (c) 2016-",
        "POSSIBILITY OF SUCH DAMAGE.",
    ),
    (
        "simdjson-src",
        "include/simdjson/internal/fast_float.h",
        "simdjson-fast_float-LICENSE.txt",
        "simdjson_fast_float by",
        "DEALINGS IN THE SOFTWARE.",
    ),
    (
        "simdjson-src",
        "src/to_chars.cpp",
        "simdjson-zmij-LICENSE.txt",
        "Zmij: https://github.com/vitaut/zmij",
        "License, Version 1.0",
    ),
)


def built_version(program: pathlib.Path) -> str:
    """The version `program` was built with, as its --version prints it: "wormhead 1.2.3 (1a2b3c4d5e6f)"."""
    run = subprocess.run([program, "--version"], capture_output=True, text=True, timeout=60, check=False)
    found = re.fullmatch(r"wormhead (\d+\.\d+\.\d+)( \(\S+\))?\s*", run.stdout)
    if run.returncode != 0 or not found:
        sys.exit(f"{program} --version printed {run.stdout!r} and returned {run.returncode}")
    return found.group(1)


def stb_licence(header: pathlib.Path) -> str:
    lines = header.read_text(encoding="utf-8", errors="replace").splitlines()
    start = next((i for i, line in enumerate(lines) if line.startswith(STB_LICENCE_START)), None)
    if start is None:
        sys.exit(f"{header} has no licence")
    end = max((i for i, line in enumerate(lines) if line == STB_LICENCE_END), default=start)
    if end <= start:
        sys.exit(f"{header}'s licence has no end after its start")
    return "\n".join(lines[start:end]) + "\n"


def source_notice(source: pathlib.Path, first: str, last: str) -> str:
    """The lines of `source` from the first one that holds `first` to the last one that holds `last`."""
    lines = source.read_text(encoding="utf-8", errors="replace").splitlines()
    start = next((i for i, line in enumerate(lines) if first in line), None)
    if start is None:
        sys.exit(f"{source} has no notice that starts with {first!r}")
    end = max((i for i, line in enumerate(lines) if last in line), default=start)
    if end <= start:
        sys.exit(f"{source}'s notice has no {last!r} after its start")
    return "\n".join(lines[start : end + 1]) + "\n"


def executable(app_dir: pathlib.Path) -> pathlib.Path:
    for name in ("wormhead.exe", "wormhead"):
        if (app_dir / name).is_file():
            return app_dir / name
    sys.exit(f"{app_dir} has no wormhead executable")


def fill(folder: pathlib.Path, app_dir: pathlib.Path, deps_dir: pathlib.Path) -> None:
    program = executable(app_dir)
    shutil.copy2(program, folder / program.name)
    for name in APP_FOLDERS:
        if not (app_dir / name).is_dir():
            sys.exit(f"{app_dir} has no {name}/: build the wormhead target first")
        shutil.copytree(app_dir / name, folder / name)
    for name in NOTICES:
        shutil.copy2(ROOT / name, folder / name)

    third_party = folder / "third-party"
    third_party.mkdir()
    for source, file, packed in LICENCES:
        path = deps_dir / source / file
        if not path.is_file():
            sys.exit(f"no {path}")
        shutil.copy2(path, third_party / packed)
    source, file, packed = STB_IMAGE
    (third_party / packed).write_text(stb_licence(deps_dir / source / file), encoding="utf-8", newline="\n")
    for source, file, packed, first, last in SOURCE_NOTICES:
        notice = source_notice(deps_dir / source / file, first, last)
        (third_party / packed).write_text(notice, encoding="utf-8", newline="\n")


def pack(folder: pathlib.Path, out: pathlib.Path, windows: bool) -> pathlib.Path:
    out.mkdir(parents=True, exist_ok=True)
    files = sorted(path for path in folder.rglob("*") if path.is_file())
    if windows:
        archive = out / f"{folder.name}.zip"
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as packed:
            for path in files:
                packed.write(path, path.relative_to(folder.parent).as_posix())
        return archive

    archive = out / f"{folder.name}.tar.gz"
    with tarfile.open(archive, "w:gz") as packed:
        packed.add(folder, arcname=folder.name, filter=owned_by_nobody)
    return archive


def owned_by_nobody(member: tarfile.TarInfo) -> tarfile.TarInfo:
    """The member without the packer's user and group, so every archive is the same whoever packs it."""
    member.uid = 0
    member.gid = 0
    member.uname = ""
    member.gname = ""
    return member


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--app-dir", type=pathlib.Path, required=True, help="the folder the executable is in")
    parser.add_argument("--deps-dir", type=pathlib.Path, required=True, help="CPM's folder of <name>-src folders")
    parser.add_argument("--platform", required=True, help="windows-x64, windows-x86, linux-x64, ...")
    parser.add_argument("--out", type=pathlib.Path, required=True, help="where the archive goes")
    parser.add_argument("--tag", help="the release's tag, v<version>, checked against the built version")
    arguments = parser.parse_args()

    version = built_version(executable(arguments.app_dir))
    if arguments.tag is not None and arguments.tag != f"v{version}":
        sys.exit(f"the tag {arguments.tag} isn't v{version}, the version wormhead was built with")

    name = f"wormhead-{version}-{arguments.platform}"
    with tempfile.TemporaryDirectory() as temporary:
        folder = pathlib.Path(temporary) / name
        folder.mkdir()
        fill(folder, arguments.app_dir, arguments.deps_dir)
        print(pack(folder, arguments.out, arguments.platform.startswith("windows")))


if __name__ == "__main__":
    main()
