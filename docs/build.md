# Building and testing Zirex

The desktop and CLI share a C++20 core. The core owns parameter validation, document revisions, review and undo. Open CASCADE builds a fresh solid for each edit. SQLite stores parameters and history. The Qt Widgets viewport draws the tessellation in software. Picking and two-point measurements operate on triangles. The editable file is independent of the display mesh.

## Linux build

Use CMake 3.22 or later, a C++20 compiler, Qt 6.4 or newer with Widgets, SQLite and OCCT 7.8 or 7.9 with TKDESTEP. The following Debian 13 packages cover the reference build. The optional tools in the test section are separate.

```sh
sudo apt-get install build-essential cmake ninja-build qt6-base-dev libsqlite3-dev \
  libocct-data-exchange-dev libocct-visualization-dev libtbb-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$PWD/out"
./out/Zirex
```

Launch the installed copy to use the logo, example files and external workers. No checkout of the reference submodules is required. The Windows cross-build uses [the locked UCRT toolchain](../packaging/windows/README.md) with runtime source packages and notices.

## Additional checks

The reference run used Blender 4.3.2, FreeCADCmd 1.0.0, OpenSCAD 2021.01, lib3mf 2.5.0 and ezdxf at the catalog revision. Install the optional applications on PATH. Use a Python environment with ezdxf and lib3mf installed.

```sh
python3 sources/fetch.py check
python3 tests/cli.py ./out/zirex-cli
python3 tests/drawing.py ./out/zirex-cli
python3 tests/three_mf.py ./out/zirex-cli
python3 tests/openscad.py ./out/zirex-cli
ZIREX_CLI="$PWD/out/zirex-cli" FREECAD_CMD=/usr/bin/freecadcmd python3 tests/freecad/test_transfer.py -v
QT_QPA_PLATFORM=offscreen ./out/Zirex --self-test /usr/bin/freecadcmd
python3 tests/blender/test_studio.py -v
```

Four CTest cases and 21 additional Python cases passed on Linux. Tests cover invalid dimensions, stale proposals, history across save and reload, STEP volume, independent DXF and 3MF readers, live dimensional changes in OpenSCAD and FreeCAD, and actual Blender output. The reference Windows executables were exercised in Wine with the offscreen Qt plugin. Native Windows display, input devices, code signing, integrations with Windows installations of external programs and industrial qualification remain unverified.

## Host contract

Use [the CLI](cli.md) without a desktop session. Native project files store editable design history. A proposal reports expected changes and never writes to the original. The host should keep track of the exact file and revision and request user review. The schema covers a single parameter change. Import of STEP preserves solids without reconstructing the original design history.
