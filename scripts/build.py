#!/usr/bin/env python3
"""Build with the selected Qt 5 qmake; keep all outputs in the workspace."""
import argparse
import os
from pathlib import Path
import platform
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def run(args, **kwargs):
    print("+", " ".join(map(str, args)), flush=True)
    return subprocess.run(list(map(str, args)), check=True, **kwargs)


def mac_options(qmake):
    if platform.system() != "Darwin":
        return []
    sdk = subprocess.check_output(["xcrun", "--sdk", "macosx", "--show-sdk-path"], text=True).strip()
    version = subprocess.check_output(["xcrun", "--sdk", "macosx", "--show-sdk-version"], text=True).strip()
    options = ["-early", "QMAKE_MAC_SDK.macosx.Path=" + sdk,
               "QMAKE_MAC_SDK.macosx.SDKVersion=" + version, "CONFIG+=sdk_no_version_check"]
    binary = subprocess.check_output(["file", str(qmake)], text=True)
    if platform.machine() == "arm64" and "x86_64" in binary and "arm64" not in binary:
        # Old Intel qmake otherwise launches xcrun as Intel. Current CLT ships
        # arm64-only libxcrun; invoke the native compiler explicitly instead.
        for variable, compiler in [("QMAKE_CC", "clang"), ("QMAKE_CXX", "clang++"), ("QMAKE_LINK", "clang++")]:
            path = subprocess.check_output(["xcrun", "--find", compiler], text=True).strip()
            options.append(variable + "=arch -arm64 " + path)
    if not (Path(sdk) / "System/Library/Frameworks/AGL.framework").exists():
        options += ["-late", "QMAKE_LIBS_OPENGL=-framework OpenGL"]
    return options


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qmake", default="qmake")
    parser.add_argument("--sndfile-root", type=Path, default=ROOT / ".deps/install")
    parser.add_argument("--tests", action="store_true")
    parser.add_argument("--run-tests", action="store_true")
    parser.add_argument("--make", dest="make_tool")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    qmake = shutil.which(args.qmake)
    if not qmake:
        parser.error("找不到 qmake，请通过 --qmake 指定 Qt 5 的 qmake")
    version = subprocess.check_output([qmake, "-query", "QT_VERSION"], text=True).strip()
    if not version.startswith("5.") or tuple(map(int, version.split("."))) < (5, 9, 2):
        parser.error("需要 Qt 5.9.2 或更新的 Qt 5")
    if not (args.sndfile_root / "include/sndfile.h").exists():
        parser.error("缺少 libsndfile；先运行 scripts/bootstrap_sndfile.py")
    build_tests = args.tests or args.run_tests
    directory = ROOT / ("build-tests" if build_tests else "build")
    directory.mkdir(exist_ok=True)
    project = ROOT / ("tests/tests.pro" if build_tests else "MyVRPlayer.pro")
    run([qmake, project, "SNDFILE_ROOT=" + str(args.sndfile_root.resolve())] + mac_options(qmake), cwd=directory)
    spec = subprocess.check_output([qmake, "-query", "QMAKE_XSPEC"], text=True).strip()
    make = args.make_tool or ("nmake" if "msvc" in spec else "mingw32-make" if os.name == "nt" else "make")
    command = [make]
    if Path(make).stem.lower() != "nmake":
        command += ["-j", str(args.jobs)]
    if platform.system() == "Darwin":
        command.append("QT_MAC_SDK_NO_VERSION_CHECK=1")
    run(command, cwd=directory)
    if args.run_tests:
        environment = os.environ.copy()
        environment.setdefault("QT_QPA_PLATFORM", "offscreen")
        environment["PATH"] = str(args.sndfile_root / "bin") + os.pathsep + environment.get("PATH", "")
        executable = directory / ("player_tests.exe" if os.name == "nt" else "player_tests")
        run([executable], cwd=directory, env=environment)


if __name__ == "__main__":
    main()
