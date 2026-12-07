#!/usr/bin/env python3
"""Download and build pinned libsndfile 1.2.2 without system installation."""
import argparse
import hashlib
from pathlib import Path
import platform
import shutil
import subprocess
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
VERSION = "1.2.2"
SHA256 = "3799ca9924d3125038880367bf1468e53a1b7e3686a934f098b7e1d286cdb80e"
URL = f"https://github.com/libsndfile/libsndfile/releases/download/{VERSION}/libsndfile-{VERSION}.tar.xz"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arch", choices=["x86_64", "arm64"], default="x86_64")
    parser.add_argument("--generator", help="例如 Visual Studio 17 2022 或 MinGW Makefiles")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    dependencies = ROOT / ".deps"
    dependencies.mkdir(exist_ok=True)
    archive = dependencies / f"libsndfile-{VERSION}.tar.xz"
    if not archive.exists():
        urllib.request.urlretrieve(URL, archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != SHA256:
        raise SystemExit("libsndfile 压缩包 SHA256 校验失败；删除 .deps 中的压缩包后重试。")
    source = dependencies / f"libsndfile-{VERSION}"
    if not source.exists():
        with tarfile.open(archive) as bundle:
            for member in bundle.getmembers():
                if not (dependencies / member.name).resolve().is_relative_to(dependencies.resolve()):
                    raise SystemExit("压缩包包含越界路径")
            bundle.extractall(dependencies, filter="data")
    command = ["cmake", "-S", str(source), "-B", str(dependencies / "build-sndfile"),
               "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DCMAKE_BUILD_TYPE=Release",
               "-DCMAKE_INSTALL_PREFIX=" + str(dependencies / "install"),
               "-DBUILD_SHARED_LIBS=ON", "-DBUILD_PROGRAMS=OFF", "-DBUILD_EXAMPLES=OFF",
               "-DBUILD_TESTING=OFF", "-DENABLE_EXTERNAL_LIBS=OFF", "-DENABLE_MPEG=OFF",
               "-DINSTALL_PKGCONFIG_MODULE=OFF"]
    if args.generator:
        command += ["-G", args.generator]
    if platform.system() == "Darwin":
        command += ["-DCMAKE_OSX_ARCHITECTURES=" + args.arch, "-DCMAKE_OSX_DEPLOYMENT_TARGET=10.12"]
    elif platform.system() == "Windows" and (not args.generator or "Visual Studio" in args.generator):
        command += ["-A", "x64"]
    subprocess.run(command, check=True)
    subprocess.run(["cmake", "--build", str(dependencies / "build-sndfile"), "--config", "Release", "--parallel", str(args.jobs)], check=True)
    subprocess.run(["cmake", "--install", str(dependencies / "build-sndfile"), "--config", "Release"], check=True)
    notices = dependencies / "install/share/licenses/libsndfile"
    notices.mkdir(parents=True, exist_ok=True)
    for name in ["COPYING", "AUTHORS"]:
        if (source / name).exists():
            shutil.copy2(source / name, notices / name)


if __name__ == "__main__":
    main()
