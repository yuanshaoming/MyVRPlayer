#!/usr/bin/env python3
"""Create a local macOS app/zip or Windows portable zip, including libraries."""
import argparse
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def output(args):
    return subprocess.check_output(list(map(str, args)), text=True)


def mac_package(destination, qt, sndfile):
    app = destination / "MyVRPlayer.app"
    shutil.copytree(ROOT / "build/MyVRPlayer.app", app, symlinks=True)
    frameworks = app / "Contents/Frameworks"
    frameworks.mkdir(exist_ok=True)
    plugins = app / "Contents/PlugIns"
    binaries = [app / "Contents/MacOS/MyVRPlayer"]
    for group, name in [("platforms", "libqcocoa.dylib"), ("audio", "libqtaudio_coreaudio.dylib"), ("styles", "libqmacstyle.dylib")]:
        source = qt / "plugins" / group / name
        if not source.exists():
            if group == "styles":
                continue
            raise SystemExit("缺少 Qt 插件：" + str(source))
        target = plugins / group / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)
        binaries.append(target)
    seen = set()
    index = 0
    while index < len(binaries):
        binary = binaries[index]
        index += 1
        identity = output(["otool", "-D", binary]).splitlines()[1:]
        for line in output(["otool", "-L", binary]).splitlines()[1:]:
            dependency = line.strip().split(" (", 1)[0]
            if dependency in identity or dependency.startswith(("/System/", "/usr/lib/")):
                continue
            framework = re.search(r"(Qt[^/]+\.framework/Versions/[^/]+/[^/]+)$", dependency)
            if framework:
                relative = framework.group(1)
                name = relative.split("/", 1)[0]
                source = qt / "lib" / name
                target = frameworks / name
                if name not in seen:
                    shutil.copytree(source, target, symlinks=True,
                                    ignore=shutil.ignore_patterns("Headers", "*.prl", "*_debug", "_CodeSignature"))
                    seen.add(name)
                    binaries.append(frameworks / relative)
                replacement = "@rpath/" + relative
            elif "sndfile" in dependency:
                name = Path(dependency).name
                target = frameworks / name
                if name not in seen:
                    shutil.copy2(sndfile / "lib" / name, target)
                    seen.add(name)
                    binaries.append(target)
                replacement = "@rpath/" + name
            else:
                raise SystemExit("尚未打包的非系统依赖：" + dependency)
            if dependency != replacement:
                subprocess.run(["install_name_tool", "-change", dependency, replacement, str(binary)], check=True)
        # Remove build-machine search paths so validation cannot accidentally
        # load libraries from the developer's Qt or .deps installation.
        paths = re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (.+?) \(offset", output(["otool", "-l", binary]))
        for path in paths:
            if path.startswith("/"):
                subprocess.run(["install_name_tool", "-delete_rpath", path, str(binary)], check=True)
    resources = app / "Contents/Resources"
    resources.mkdir(exist_ok=True)
    (resources / "qt.conf").write_text("[Paths]\nPlugins = PlugIns\n", encoding="utf-8")
    subprocess.run(["codesign", "--force", "--deep", "--sign", "-", str(app)], check=True)
    subprocess.run(["codesign", "--verify", "--deep", "--strict", str(app)], check=True)
    return app


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qmake", default="qmake")
    parser.add_argument("--sndfile-root", type=Path, default=ROOT / ".deps/install")
    args = parser.parse_args()
    qt = Path(output([args.qmake, "-query", "QT_INSTALL_PREFIX"]).strip())
    name = "MyVRPlayer-macos" if platform.system() == "Darwin" else "MyVRPlayer-windows"
    destination = ROOT / "dist" / name
    destination.mkdir(parents=True, exist_ok=False)
    if platform.system() == "Darwin":
        mac_package(destination, qt, args.sndfile_root)
    elif os.name == "nt":
        candidates = [ROOT / "build/release/MyVRPlayer.exe", ROOT / "build/MyVRPlayer.exe"]
        executable = next((path for path in candidates if path.exists()), None)
        if executable is None:
            raise SystemExit("请先构建 Release 版本")
        target = destination / executable.name
        shutil.copy2(executable, target)
        for file in (args.sndfile_root / "bin").glob("*sndfile*.dll"):
            shutil.copy2(file, destination)
        if not list(destination.glob("*sndfile*.dll")):
            raise SystemExit("缺少 libsndfile DLL")
        subprocess.run([str(qt / "bin/windeployqt.exe"), "--release", "--no-translations", str(target)], check=True)
    else:
        raise SystemExit("当前发布脚本支持 macOS 和 Windows")
    for filename in ["README.md", "THIRD_PARTY_NOTICES.md"]:
        shutil.copy2(ROOT / filename, destination)
    shutil.copytree(ROOT / "docs", destination / "docs")
    licenses = args.sndfile_root / "share/licenses"
    if licenses.exists():
        shutil.copytree(licenses, destination / "licenses")
    else:
        raise SystemExit("缺少依赖许可证；请先运行 bootstrap_sndfile.py")
    qt_licenses = qt.parent.parent / "Licenses"
    if qt_licenses.exists():
        shutil.copytree(qt_licenses, destination / "licenses/Qt")
    kissfft = destination / "licenses/kissfft"
    kissfft.mkdir()
    for filename in ["COPYING", "LICENSES/BSD-3-Clause"]:
        shutil.copy2(ROOT / "third_party/kissfft" / filename, kissfft / Path(filename).name)
    archive = ROOT / "dist" / name
    if platform.system() == "Darwin":
        # ditto preserves framework symlinks and the application signature.
        subprocess.run(["ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", str(destination), str(archive) + ".zip"], check=True)
    else:
        shutil.make_archive(str(archive), "zip", destination.parent, destination.name)
    print("发布包：", str(archive) + ".zip")


if __name__ == "__main__":
    main()
