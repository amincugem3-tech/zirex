"""Install a private Windows portable tree and check its native import closure."""

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
HOME = Path(os.environ["WIN_HOME"]).resolve()
SDK = HOME / "ucrt64"
TRIPLET = "x86_64-w64-mingw32ucrt"
LOCK = json.loads((HERE / "dependencies.lock.json").read_text(encoding="utf-8"))
PROVIDERS = {dll.lower(): package for package, record in LOCK.items()
             for dll in record.get("dlls", [])}
# DLLs supplied by Windows 11 itself. Fail on any unrecognized external dependency.
SYSTEM = set("""
dnsapi iphlpapi secur32 winhttp advapi32 authz bcrypt bcryptprimitives comctl32 comdlg32 crypt32 d3d11 d3d12 d3d9
dwmapi dwrite dxgi gdi32 imm32 kernel32 mpr mscms netapi32 ntdll ole32 oleaut32
rpcrt4 setupapi shcore shell32 shlwapi user32 userenv usp10 uxtheme version winmm
ws2_32 wsock32 wtsapi32
""".split())


def pe_imports(path):
    out = subprocess.check_output(
        [HOME / "tc/usr/bin" / (TRIPLET + "-objdump"), "-p", path],
        text=True, errors="replace")
    if "file format pei-x86-64" not in out:
        raise ValueError(f"{path} isn't a PE32+ x86-64 executable")
    for imp in re.findall(r"DLL Name:\s*(\S+)", out):
        lib = imp.lower()
        if lib.startswith("api-ms-win-") or lib.removesuffix(".dll") in SYSTEM:
            continue
        if lib not in PROVIDERS:
            raise ValueError(f"Unresolved dependency of {path.name}: {imp}")
        yield lib


def copy_libraries(stage):
    dlls = {}
    for folder in (SDK / "bin", HOME / "ffmpeg/bin", HOME / "extra/bin"):
        for path in folder.glob("*.dll"):
            dlls[path.name.lower()] = path
    pending = list(stage.glob("*.exe"))
    # Qt loads these at runtime. Start the PE dependency walk from the
    # plugins too so qjpeg's libjpeg DLL and license follow the same rules.
    for relative in ("platforms/qwindows.dll", "platforms/qoffscreen.dll",
                     "imageformats/qjpeg.dll"):
        dest = stage / relative
        dest.parent.mkdir(exist_ok=True)
        shutil.copy2(SDK / "share/qt6/plugins" / relative, dest)
        pending.append(dest)
    copied = set()
    while pending:
        path = pending.pop()
        for lib in pe_imports(path):
            if lib in copied:
                continue
            src = dlls[lib]
            # Do not silently substitute the default optional codec builds.
            if PROVIDERS[lib] == "tiff" and src.parent != HOME / "extra/bin":
                raise ValueError("Missing standalone TIFF build")
            if PROVIDERS[lib] == "ffmpeg" and src.parent != HOME / "ffmpeg/bin":
                raise ValueError("Missing local FFmpeg build")
            dest = stage / src.name
            shutil.copy2(src, dest)
            copied.add(lib)
            pending.append(dest)
    for folder in ("XSTEPResource", "XSMessage", "SHMessage"):
        shutil.copytree(SDK / "share/opencascade/resources" / folder,
                        stage / "resources" / folder)
    (stage / "qt.conf").write_text("[Paths]\nPrefix=.\nPlugins=.\n", encoding="ascii")


def copy_notices(stage):
    licenses = stage / "licenses"
    licenses.mkdir(exist_ok=True)
    recipes = licenses / "windows-build"
    recipes.mkdir()
    for name in ("build.sh", "dependencies.lock.json", "package.py", "prepare.py",
                 "README.md", "toolchain.cmake", "NOTICES.txt"):
        shutil.copy2(HERE / name, recipes)
    records = {}
    for path in sorted(stage.rglob("*.dll")):
        name = PROVIDERS[path.name.lower()]
        record = records.setdefault(name, LOCK[name].copy())
        record.setdefault("installed", []).append(str(path.relative_to(stage)))
    for name, record in records.items():
        dest = licenses / name
        dest.mkdir(exist_ok=True)
        if name == "icu":
            shutil.copy2(next((SDK / "share/icu").glob("*/LICENSE")), dest)
        elif name == "jxrlib":
            header = (SDK / "include/jxrlib/JXRGlue.h").read_text(encoding="utf-8")
            (dest / "LICENSE.txt").write_text(header.split("#pragma once")[0], encoding="utf-8")
        elif name == "ffmpeg":
            shutil.copy2(HOME / "ffmpeg-9.0.3/COPYING.LGPLv2.1", dest)
            shutil.copy2(HOME / "ffmpeg-9.0.3/LICENSE.md", dest)
        elif name == "tiff":
            shutil.copy2(HOME / "tiff-4.7.2/LICENSE.md", dest)
        else:
            for folder in record["licenses"]:
                shutil.copytree(SDK / "share/licenses" / folder, dest, dirs_exist_ok=True)
            if name == "qt6-base":
                shutil.copy2(next((SDK / "share/qt6/sbom").glob("qtbase-*.spdx")), dest)
        if not any(dest.iterdir()):
            raise ValueError("Missing notice for " + name)
    (licenses / "packages.json").write_text(
        json.dumps(records, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    (licenses / "SOURCES.txt").write_text(
        (HERE / "NOTICES.txt").read_text(encoding="utf-8") + "\n\n"
        + "\n\n".join(f"{key} {rec['version']}\n{rec['source']}"
                       for key, rec in sorted(records.items())) + "\n", encoding="utf-8")


def archive(stage):
    files = sorted(path for path in stage.rglob("*") if path.is_file())
    hashes = [f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.relative_to(stage)}"
              for path in files]
    manifest = stage / "SHA256SUMS.txt"
    manifest.write_text("\n".join(hashes) + "\n", encoding="utf-8")
    target = stage.parent / "Zerix-windows-x64.zip"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as out:
        for path in files + [manifest]:
            out.write(path, "Zerix/" + path.relative_to(stage).as_posix())
    with zipfile.ZipFile(target) as packed:
        if packed.testzip() is not None:
            raise RuntimeError("Zip integrity test failed")
    return target


def main():
    dist = HOME / "dist"
    dist.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dist) as temp:
        stage = Path(temp) / "Zerix"
        subprocess.run(["cmake", "--install", HOME / "build", "--strip", "--prefix", stage],
                       check=True)
        for file in ("Zerix.exe", "zerix-cli.exe", "zerix-agent.exe", "assets/zerix.png",
                     "assets/zerix-intro.mjpg", "assets/zerix-intro.json",
                     "docs/align.md", "docs/align.jpg", "examples/align-job.json",
                     "docs/rotate.md", "docs/rotate.jpg", "examples/rotate-job.json",
                     "docs/move.md", "docs/move.png", "examples/move-job.json",
                     "labs/mold/example/index.html", "labs/mold/example/candidate.zasm",
                     "labs/mold/example/study.json", "labs/mold/example/study.csv",
                     "assets/zerix.svg", "labs/housing/build.py", "labs/housing/template.html", "labs/housing/README.md",
                     "labs/housing/example/index.html", "labs/housing/example/comparison.json",
                     "labs/housing/example/housing.zasm", "labs/housing/example/housing-35.zasm",
                     "labs/housing/example/housing.step", "labs/housing/example/housing-35.step",
                     "labs/housing/example/housing.glb", "labs/housing/example/housing-35.glb",
                     "labs/housing/example/housing.csv", "labs/housing/example/housing-35.csv",
                     "labs/housing/example/housing.json", "labs/housing/example/housing-35.json",
                     "labs/housing/example/wall.png", "labs/housing/example/wall-sizes.png", "labs/housing/example/wall-sheet.png",
                     "docs/studio.md", "docs/start.png", "docs/studio.png", "docs/commands.png",
                     "assets/Vazirmatn.ttf", "licenses/Vazirmatn-OFL.txt",
                     "docs/fit-study.md", "docs/fit-study.png", "docs/fit-study-sheet.png",
                     "examples/fit-study.json", "labs/fit-study/README.md", "labs/fit-study/build.py",
                     "labs/fit-study/template.html", "labs/fit-study/example/index.html",
                     "labs/fit-study/example/viewer.js", "labs/fit-study/example/THREE-LICENSE.txt",
                     "labs/fit-study/example/study.json", "labs/fit-study/example/study.csv",
                     "labs/fit-study/example/balanced.step", "labs/fit-study/example/source.zasm",
                     "labs/fit-study/example/option-3.glb", "labs/fit-study/example/option-3.zasm",
                     "labs/fit-study/example/option-5.glb", "labs/fit-study/example/option-5.zasm",
                     "labs/fit-study/example/option-4.glb", "labs/fit-study/example/option-4.zasm",
                     "docs/fit-window.md", "docs/fit-window.png", "docs/fit-window-sheet.png",
                     "examples/window-settings.json", "labs/window/README.md", "labs/window/build.py",
                     "labs/window/template.html", "labs/window/example/index.html", "labs/window/example/before.zasm",
                     "labs/window/example/after.zasm", "labs/window/example/after.step", "labs/window/example/after.glb",
                     "labs/window/example/before.json", "labs/window/example/after.json", "labs/window/example/after.csv",
                     "docs/fit.md", "docs/fit.png", "docs/fit-sheet.png", "examples/fit-job.json", "examples/fit-settings.json",
                     "labs/fit/README.md", "labs/fit/build.py", "labs/fit/template.html",
                     "labs/fit/example/index.html", "labs/fit/example/housing.zasm", "labs/fit/example/housing.glb",
                     "labs/fit/example/bore.step", "labs/fit/example/shaft.step",
                     "labs/fit/example/fits.json", "labs/fit/example/fit.csv", "labs/fit/example/fit.json",
                     "docs/delta.md", "docs/delta.png", "docs/delta-sheet.png", "examples/delta-job.json",
                     "labs/delta/README.md", "labs/delta/build.py", "labs/delta/template.html",
                     "labs/delta/example/index.html", "labs/delta/example/before.zasm", "labs/delta/example/after.zasm",
                     "labs/delta/example/before.step", "labs/delta/example/after.step", "labs/delta/example/changes.glb",
                     "labs/delta/example/added.step", "labs/delta/example/removed.step",
                     "labs/delta/example/delta.csv", "labs/delta/example/delta.json",
                     "docs/caliper.md", "docs/caliper.png", "docs/caliper-sheet.png", "examples/caliper-job.json",
                     "docs/surface-wall.png", "docs/surface-sizes.png", "labs/caliper/build.py", "labs/caliper/template.html",
                     "labs/caliper/example/index.html", "labs/caliper/example/caliper.csv", "labs/caliper/example/caliper.json",
                     "labs/caliper/example/housing-3.zasm", "labs/caliper/example/housing-3.step",
                     "labs/caliper/example/housing-3.glb", "labs/caliper/example/comparison.json",
                     "docs/wall.png", "docs/wall-sheet.png", "docs/wall-sizes.png", "docs/wall.md",
                     "examples/housing.zasm", "examples/wall-job.json",
                     "docs/draft.md", "docs/draft.png", "docs/draft-sheet.png",
                     "examples/mold.zasm", "examples/draft-job.json", "labs/mold/draft_study.py", "labs/mold/README.md",
                     "docs/intro.jpg", "docs/cameras.png", "docs/camera-sheet.png",
                     "services/ai/zerix_ai.py", "services/ai/demo.py", "services/ai/README.md", "services/ai/live_demo.py",
                     "schemas/tools-v1.json", "schemas/tools-live-v1.json",
                     "licenses/meshoptimizer.txt", "licenses/meshoptimizer-NOTICE.txt",
                     "docs/audit.md", "docs/audit.png", "examples/audit-job.json", "services/ai/audit.py",
                     "labs/audit/index.html", "labs/audit/build.py", "labs/audit/shuttle-audit.json",
                     "labs/audit/shuttle-short-audit.json", "examples/shuttle-first.zasm",
                     "examples/shuttle-short.glb", "examples/shuttle-short.zmotion",
                     "examples/shuttle.zasm", "examples/shuttle.zmotion", "examples/shuttle.glb",
                     "docs/guard.md", "docs/guard.png", "docs/dash.png", "examples/guard-job.json",
                     "labs/guard/index.html", "labs/guard/build.py", "labs/guard/guard.json", "labs/guard/README.md",
                     "examples/dash.zasm", "examples/dash.zmotion", "examples/dash.glb",
                     "services/ai/sweep.py", "services/ai/fixture_study.py", "docs/sweep.md", "docs/sweep.png",
                     "docs/fixture.png", "docs/fixture-comparison.png", "examples/sweep-job.json",
                     "examples/fixture.glb", "examples/fixture-low.glb", "examples/fixture-selected.glb",
                     "examples/fixture.zasm", "examples/fixture-low.zasm", "examples/fixture-selected.zasm",
                     "examples/fixture.mp4", "examples/fixture.zmotion", "examples/fixture-sweep.csv",
                     "examples/fixture-sweep.html", "examples/fixture-low-sweep.html",
                     "examples/fixture-sweep.json", "examples/fixture-low-sweep.json",
                     "docs/motion.md", "docs/motion.png", "examples/motion-job.json",
                     "examples/hinge.glb", "examples/slider.glb", "examples/hinge.mp4",
                     "labs/scara/index.html", "labs/scara/README.md", "labs/scara/robot.blend", "labs/scara/robot.png",
                     "labs/scara/robot.step", "labs/scara/robot.FCStd", "labs/scara/links.dxf", "labs/scara/links.svg",
                     "labs/scara/robot_freecad.py", "labs/scara/SCARA.FCMacro", "labs/scara/arm_drawing.py",
                     "labs/scara/blender_studio.py",
                     "services/ai/trajectory.py", "docs/sequence.md", "docs/sequence.png", "docs/trace.png", "docs/robot.png",
                     "examples/robot.glb", "examples/robot.mp4", "examples/robot.zasm", "examples/robot.zmotion",
                     "examples/stage.zmotion", "examples/robot.csv", "examples/trajectory.html", "examples/sequence-job.json",
                     "services/ai/sheet_metal.py", "docs/sheet-metal.md", "docs/sheet-metal.png", "docs/rail.png",
                     "examples/sheet.zasm", "examples/sheet.step", "examples/sheet-job.json", "examples/sheet.svg",
                     "examples/sheet.csv", "examples/sheet.dxf", "examples/sheet-lab.html",
                     "services/ai/section_study.py", "docs/sections.md", "docs/section.png", "docs/section-study.png",
                     "examples/section-job.json", "examples/section-assembly.svg", "examples/section-plate.dxf",
                     "examples/section-study.csv", "examples/section-study.json", "examples/section-study.svg",
                     "examples/section-study.html",
                     "services/ai/plate_design.py", "docs/machining.md", "docs/cuts.png", "docs/machining.png",
                     "examples/machining-job.json", "examples/machining.zasm", "examples/machined-layout.dxf",
                     "examples/machined-wide.step", "examples/machined-wide.zasm",
                     "services/ai/fit_study.py", "docs/parameters.md", "docs/parameters.png", "docs/variants.png",
                     "examples/parameters.zasm", "examples/parameters-job.json", "examples/parameters.csv",
                     "examples/pattern-seed.zasm", "examples/flange-job.json", "docs/pattern.png", "docs/live.png", "docs/ai.png", "examples/ai-job.json", "examples/support.zasm",
                     "services/blender/studio.py", "services/freecad/part.FCMacro",
                     "examples/drive.zasm", "examples/flange.zasm", "services/blender/assembly.py",
                     "examples/stage.zasm", "examples/duct.zasm", "examples/bracket.zasm",
                     "examples/bearing.zasm", "START.html", "docs/study.png", "docs/mass.png",
                     "examples/mount.zirex", "licenses/TinyGLTF.txt",
                     "licenses/Clipper2.txt", "licenses/Clipper2-NOTICE.txt", "licenses/TinyGLTF-NOTICE.txt"):
            if not (stage / file).is_file():
                raise RuntimeError(f"Required file missing: {file}")
        subprocess.run([sys.executable, HERE.parents[1] / "tests/intro.py", stage / "assets"],
                       check=True)
        copy_libraries(stage)
        copy_notices(stage)
        target = archive(stage)
        dest = dist / "Zerix"
        if dest.exists():
            if not (dest / "SHA256SUMS.txt").is_file() or not (dest / "Zerix.exe").is_file():
                raise RuntimeError("Refusing to overwrite an unrelated directory")
            dest.rename(Path(temp) / "previous-build")
        stage.rename(dest)
        output = target.replace(dist / target.name)
        print(f"{output.name}  {output.stat().st_size} bytes")
        digest = hashlib.sha256(output.read_bytes()).hexdigest()
        output.with_suffix(".zip.sha256").write_text(
            f"{digest}  {output.name}\n", encoding="ascii")
        print(f"SHA256 {digest}")


if __name__ == "__main__":
    main()
