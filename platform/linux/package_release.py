#!/usr/bin/env python3
"""Makes Solar2D-Linux-<version>-x64.tgz from the build folder of build_release.sh, with the libraries that distributions do not share."""

from __future__ import annotations

import argparse
import os
import re
import shutil
import signal
import subprocess
import sys
import tarfile
import tempfile
from dataclasses import dataclass
from pathlib import Path

from package_libraries import NEWEST_VERSIONS, PREFERRED_FOLDERS, SYSTEM_LIBRARIES, WEB_VIEW_LIBRARIES

SOURCE = Path(__file__).resolve().parents[2]
PACKAGE_FILES = SOURCE / "platform/linux/package"
DESKTOP_ENTRY = SOURCE / "platform/linux/solar2d-simulator.desktop.in"
ICONS = SOURCE / "platform/linux/snapcraft/snap/gui"

COMMAND_TIMEOUT = 600
OUTPUT_LIMIT = 1_000_000

PROGRAM_FOLDER = "bin/Solar2D"
LIBRARY_FOLDER = "lib"
WEB_VIEW_FOLDER = "webview"
LINUX_TEMPLATE = "linuxtemplate_x64.tgz"
TEMPLATES = {"HTML5": "webtemplate.zip", "Windows": "AppTemplates/Win32/Template.zip", "Android": "Native/Corona/android/resource/android-template.zip"}

LIBRARY_FOLDERS = ("usr/lib/x86_64-linux-gnu", "lib/x86_64-linux-gnu")
COMMON_LICENSE = re.compile(r"\b(?:Apache|GFDL|GPL|LGPL|MPL)-\d(?:\.\d)?")
X86_64_ELF = re.compile(rb"\x7fELF\x02\x01.{12}\x3e\x00", re.DOTALL)


class PackageError(Exception):
    pass


@dataclass
class Binary:
    needed: list[str]
    search_folders: list[Path]
    versions: set[tuple[str, str]]


def run(command: list[str | Path], environment: dict[str, str] | None = None) -> str:
    """The command's output. Raises PackageError when it fails or runs too long."""
    process = subprocess.Popen([str(word) for word in command], env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)

    try:
        output, _ = process.communicate(timeout=COMMAND_TIMEOUT)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        process.communicate()
        raise PackageError(f"{command[0]} was still running after {COMMAND_TIMEOUT} s")

    text = output[-OUTPUT_LIMIT:].decode(errors="replace")

    if process.returncode != 0:
        raise PackageError(f"{' '.join(str(word) for word in command)}\nended with {process.returncode}:\n{text}")

    return text


def is_binary(path: Path) -> bool:
    if path.is_symlink() or not path.is_file():
        return False

    with open(path, "rb") as file:
        return X86_64_ELF.match(file.read(20)) is not None


def read_binary(path: Path) -> Binary:
    headers = run(["objdump", "-p", path], os.environ | {"LC_ALL": "C"})
    folders = [folder for paths in re.findall(r"^\s+(?:RPATH|RUNPATH)\s+(\S+)$", headers, re.MULTILINE) for folder in paths.split(":")]

    # A library without a path of its own is found through the path of the program that loads it.
    search_folders = [Path(folder.replace("$ORIGIN", str(path.parent))) for folder in folders] or [path.parent]
    references = headers.partition("Version References:")[2]

    return Binary(
        needed=re.findall(r"^\s+NEEDED\s+(\S+)$", headers, re.MULTILINE),
        search_folders=search_folders,
        versions=set(re.findall(r"\b(GLIBC|GLIBCXX|CXXABI)_(\d+(?:\.\d+)*)\b", references)),
    )


def find_library(root: Path, name: str) -> Path:
    folders = [f"{LIBRARY_FOLDERS[0]}/{PREFERRED_FOLDERS[name]}"] if name in PREFERRED_FOLDERS else LIBRARY_FOLDERS

    for folder in folders:
        library = root / folder / name

        if library.exists():
            return library.resolve()

    raise PackageError(f"{name} is not in {' or '.join(str(root / folder) for folder in folders)}")


def find_debian_package(root: Path, library: Path) -> str:
    installed = "/" + str(library.relative_to(root.resolve()))
    names = {installed, installed[len("/usr"):] if installed.startswith("/usr/") else f"/usr{installed}"}

    for file_list in sorted((root / "var/lib/dpkg/info").glob("*.list")):
        if names.intersection(file_list.read_text(encoding="utf-8").splitlines()):
            return file_list.stem.partition(":")[0]

    raise PackageError(f"no Debian package has {library}, so its licence is unknown")


def copy_license(root: Path, library: Path, folder: Path) -> None:
    package = find_debian_package(root, library)
    text_file = root / "usr/share/doc" / package / "copyright"

    if not text_file.is_file():
        raise PackageError(f"the package {package} has no licence text in {text_file}")

    folder.mkdir(exist_ok=True)
    shutil.copyfile(text_file, folder / f"{package}.txt")

    # Debian's texts only name the licences that many packages share.
    for name in set(COMMON_LICENSE.findall(text_file.read_text(encoding="utf-8", errors="replace"))):
        shared_text = root / "usr/share/common-licenses" / name

        if not shared_text.is_file():
            shared_text = shared_text.with_name(name.removesuffix(".0"))

        shutil.copyfile(shared_text, folder / f"{shared_text.name}.txt")


def bundle_libraries(folder: Path, root: Path) -> None:
    """Puts the libraries that the programs in the folder need, and that systems may lack, into its library folder."""
    libraries = folder / LIBRARY_FOLDER
    waiting = [path for path in sorted(folder.iterdir()) if is_binary(path)]

    while waiting:
        for name in read_binary(waiting.pop()).needed:
            target = libraries / name

            if name in SYSTEM_LIBRARIES or target.exists():
                continue

            library = find_library(root, name)
            libraries.mkdir(exist_ok=True)
            shutil.copyfile(library, target)
            target.chmod(0o755)
            run(["strip", "--strip-unneeded", target])
            copy_license(root, library, libraries / "licenses")
            waiting.append(target)


def is_too_new(family: str, version: str) -> bool:
    return tuple(map(int, version.split("."))) > tuple(map(int, NEWEST_VERSIONS[family].split(".")))


def find_problems(folder: Path) -> list[str]:
    """What keeps the binaries in the folder from running on every supported system."""
    problems = []

    for path in sorted(folder.rglob("*")):
        relative = path.relative_to(folder)

        # Android's libraries come from its own toolchain.
        if "android" in relative.parts or not is_binary(path):
            continue

        binary = read_binary(path)
        system_libraries = SYSTEM_LIBRARIES.keys() | (WEB_VIEW_LIBRARIES.keys() if WEB_VIEW_FOLDER in relative.parts else set())
        problems += [f"{relative} needs {family}_{version}, and the newest allowed is {NEWEST_VERSIONS[family]}" for family, version in sorted(binary.versions) if is_too_new(family, version)]

        for name in binary.needed:
            if name not in system_libraries and not any((search_folder / name).is_file() for search_folder in binary.search_folders):
                problems.append(f"{relative} needs {name}, which is neither in the package nor in package_libraries.py")

    return problems


def check(folder: Path, description: str) -> None:
    problems = find_problems(folder)

    if problems:
        raise PackageError(f"{description} would not run on every supported system:\n" + "\n".join(problems))


def normalize(member: tarfile.TarInfo) -> tarfile.TarInfo:
    member.uid = member.gid = 0
    member.uname = member.gname = "root"
    member.mtime = int(member.mtime)
    member.mode = 0o755 if member.isdir() or member.mode & 0o100 else 0o644
    return member


def write_archive(archive: Path, folder: Path, name: str) -> None:
    with tarfile.open(archive, "w:gz", format=tarfile.GNU_FORMAT) as tar:
        tar.add(folder, arcname=name, filter=normalize)


def complete_linux_template(template: Path, root: Path, work: Path) -> None:
    """Players have the same distributions, so apps carry the libraries too."""
    folder = work / "template"
    folder.mkdir()
    run(["tar", "-xzf", template, "-C", folder])

    for path in folder.iterdir():
        if is_binary(path):
            run(["strip", path])

    bundle_libraries(folder, root)
    check(folder, LINUX_TEMPLATE)
    write_archive(template, folder, ".")


def stage_package(build: Path, root: Path, package: Path, work: Path) -> None:
    run(["cmake", "--install", build, "--prefix", package, "--strip"])
    programs = package / PROGRAM_FOLDER

    # The entry holds the folder of the installation, so install.sh writes it.
    entry_folder = package / "share/applications"
    (entry_folder / DESKTOP_ENTRY.stem).unlink()
    shutil.copy(DESKTOP_ENTRY, entry_folder)

    for name in ("install.sh", "uninstall.sh"):
        shutil.copy(PACKAGE_FILES / name, package)
        (package / name).chmod(0o755)

    shutil.copy(SOURCE / "LICENSE.md", programs)
    bundle_libraries(programs, root)
    complete_linux_template(programs / "Resources" / LINUX_TEMPLATE, root, work)
    check(package, "the package")


def write_app_dir(package: Path, app_dir: Path) -> None:
    """The folder that appimagetool turns into an AppImage."""
    if app_dir.exists():
        shutil.rmtree(app_dir)

    shutil.copytree(package, app_dir / "usr", symlinks=True, ignore=shutil.ignore_patterns("install.sh", "uninstall.sh", DESKTOP_ENTRY.name))
    shutil.copy(PACKAGE_FILES / "AppRun", app_dir)
    (app_dir / "AppRun").chmod(0o755)

    entry = DESKTOP_ENTRY.read_text(encoding="utf-8").replace('"@SIMULATOR@"', "Solar2DSimulator")

    for folder in (app_dir, app_dir / "usr/share/applications"):
        (folder / DESKTOP_ENTRY.stem).write_text(entry, encoding="utf-8")

    shutil.copy(ICONS / "solar2d.svg", app_dir / "solar2d-simulator.svg")
    shutil.copy(ICONS / "solar2d.png", app_dir / ".DirIcon")


def folder_size(folder: Path) -> int:
    return sum(path.stat().st_size for path in folder.rglob("*") if path.is_file())


def print_summary(package: Path, archive: Path) -> None:
    programs = package / PROGRAM_FOLDER

    for library in sorted((programs / LIBRARY_FOLDER).glob("*.so*")):
        print(f"{library.stat().st_size:>10}  {library.name}")

    for platform, template in TEMPLATES.items():
        print(f"template of {platform} apps: {'yes' if (programs / 'Resources' / template).is_file() else 'no, this Simulator cannot build them'}")

    print(f"live builds: {'yes' if (programs / 'Solar2DLiveServer').is_file() else 'no, build with libevent-dev to add them'}")
    print(f"web views: {'yes' if (programs / 'Resources' / WEB_VIEW_FOLDER).is_dir() else 'no, build with CEF to add them'}")
    print(f"{archive}: {archive.stat().st_size} bytes, unpacked {folder_size(package)}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="build folder of build_release.sh")
    parser.add_argument("--sysroot", type=Path, default=Path("/"), help="the folder that was given to build_release.sh with --sysroot")
    parser.add_argument("--out", type=Path, default=Path("."), help="folder for the package (default: the current one)")
    parser.add_argument("--appdir", type=Path, help="also write this folder, for appimagetool; an earlier one is replaced")
    arguments = parser.parse_args()

    try:
        version = (arguments.build / "version.txt").read_text(encoding="utf-8").strip()
        name = f"Solar2D-Linux-{version}-x64"
        archive = arguments.out / f"{name}.tgz"
        arguments.out.mkdir(parents=True, exist_ok=True)

        if arguments.appdir and arguments.appdir.exists() and not (arguments.appdir / "AppRun").is_file():
            raise PackageError(f"{arguments.appdir} exists and is not an AppDir")

        with tempfile.TemporaryDirectory(prefix="package-", dir=arguments.out) as work:
            package = Path(work) / name
            stage_package(arguments.build, arguments.sysroot, package, Path(work))
            write_archive(archive, package, name)

            if arguments.appdir:
                write_app_dir(package, arguments.appdir)

            print_summary(package, archive)
    except (PackageError, OSError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
