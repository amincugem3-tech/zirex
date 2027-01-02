# Building and testing Zerix

Zerix 0.27.0 uses C++20, Qt Widgets and Open CASCADE. Both the desktop editor and CLI rebuild exact geometry from dimensions. The viewport draws a tessellation in software. Two-point picking uses triangles, while assembly interference checks use the underlying solids. Single-part projects (`.zirex`) store parameters and edit history in SQLite. Assembly projects (`.zasm`) store the current components, parent relationships, offsets and embedded STEP geometry in JSON. Assembly undo history lasts for the session.

## Linux build

Use CMake 3.22 or later, a C++20 compiler, Qt 6.4 or newer with Widgets and Network, SQLite and OCCT 7.8 or 7.9 with TKDESTEP. The following Debian 13 packages cover the reference build. The optional tools in the test section are separate.

```sh
sudo apt-get install build-essential cmake ninja-build qt6-base-dev libsqlite3-dev \
  libocct-data-exchange-dev libocct-visualization-dev libtbb-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$PWD/out"
./out/Zerix
```

Launch the installed copy to use its included assets, examples and external workers. The default window starts with an empty assembly. Open the gear example explicitly from **File → Examples → Twin gear drive**. Use `./out/Zerix --part` for the single-part editor. It starts with a plain 80 × 50 × 10 mm plate and offers the drilled model under **File → Mounting plate example**. No checkout of the reference submodules is required. The Windows cross-build targets Windows 10 22H2 and Windows 11 on x64. It uses [the locked UCRT toolchain](../packaging/windows/README.md) with runtime source packages and notices. Current Windows executable checks run under Wine 10. Native Windows validation is pending.

## Studio workspace

Launch `./out/Zerix --no-intro` to skip the startup film once. Choose **Empty workspace** to dismiss the start panel. The **Show on startup** checkbox on that panel controls its visibility separately from the film. **Help → Start panel** restores it when the scene is empty. Use `./out/Zerix --no-intro --classic` for the light appearance in this process. Both modes start with zero components. Passing a project path opens that file directly.

Run the [workspace](studio.md) and command search checks either with CTest or against the installed executable.

```sh
ctest --test-dir build -R '^(studio-ui|command-search|move-ui|rotate-ui|align-ui|agent-alignment|agent-translation|agent-rotation)$' --output-on-failure
QT_QPA_PLATFORM=offscreen ./out/Zerix --test-align
QT_QPA_PLATFORM=offscreen ./out/Zerix --test-rotate
QT_QPA_PLATFORM=offscreen ./out/Zerix --test-move
QT_QPA_PLATFORM=offscreen ./out/Zerix --test-studio
QT_QPA_PLATFORM=offscreen ./out/Zerix --test-commands
```

The [alignment](align.md) test picks the stop, scrubs the gap and applies a 60 mm shift with five descendants. The [batch example](../examples/align-job.json) exports a 12 mm gap to STEP and GLB.

The [rotation](rotate.md) test drags all three rings, checks cancellation, snapping, pivot invariance and undo. The [example batch](../examples/rotate-job.json) turns the stage arm by −45° about the world Z axis and exports the assembly to STEP and GLB.

The studio test inserts a plate and cylinder, crosses the empty state with undo and redo, filters and hides components, switches workspaces and checks that focus mode restores the previous panel layout. It also opens an example, starts a blank project with **File → New** and checks the viewport at 960 × 640. The command test searches a nested menu by path, excludes disabled and hidden entries and uses the keyboard to invoke a command after the search window closes.

Capture the empty viewport and the sample views below. The `--studio` screenshot explicitly loads the gear example. The `--motion-space` screenshot loads the SCARA robot.

```sh
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --align align.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --rotate rotate.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --move move.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --blank empty.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --studio studio.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --compact compact.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --commands commands.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --motion-space motion-space.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --focus focus.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --classic --studio light.png
```

## Compare rebuilt designs

The [fit study](fit-study.md) should return three eligible designs, nearest index 3 and balanced index 4. Use new paths for all output files.

```sh
./out/zerix-cli fit-study examples/parameters.zasm examples/fit-study.json options.csv
./out/zerix-cli fit-study-save examples/parameters.zasm examples/fit-study.json 4 balanced.zasm
QT_QPA_PLATFORM=offscreen ./out/Zerix --test-fit-study
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --fit-study fit-study.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --fit-study-sheet fit-study-sheet.png
python3 -B tests/fit_study_lab.py ./out/zerix-agent
python3 -B labs/fit-study/build.py --agent ./out/zerix-agent --out design-study
```

Open `design-study/index.html` offline. The prebuilt viewer and its license are copied from the repository. See the [lab instructions](../labs/fit-study/README.md) to rebuild the viewer from source.

## Check shaft and bore fits

Run the [single fit check](fit.md) on the linked assembly. The sample contains eight candidate pairs. Its main bore on component 2 and the shaft on component 1 overlap by 32 mm. With the example operating conditions, expect `minRadialMm` near 0.1290596 and `meetsRequirement` false.

```sh
ctest --test-dir build -R fit --output-on-failure
./out/zerix-cli fits examples/parameters.zasm
./out/zerix-cli fit examples/parameters.zasm 2 7 1 2 --settings examples/fit-settings.json
QT_QPA_PLATFORM=offscreen ./out/Zerix --test-fit-window
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --fit-window fit-window.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --fit-window-sheet fit-window-sheet.png
python3 -B labs/window/build.py --agent ./out/zerix-agent --out window-study
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --fit fit.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --fit-sheet fit-sheet.png
python3 -B labs/fit/build.py --agent ./out/zerix-agent --out fit-study
```

The `fit_scan` test includes separate STEP round trips, interrupted cylinders, axis reversal, offsets, and a translated and rotated fit. Use the live MCP suite below to test the read-only editor connection separately. The offline exercise builder expects a fresh output directory.

## Check revision comparison

The [revision comparison](delta.md) uses OCCT solid partitions and matches planar and cylindrical faces independently. Run these commands from the source directory after installing. The housing has one outer diameter change from 52 to 54 mm. Expect about 3497.64 mm³ added and zero removed when comparing the original to the 3 mm STEP revision.

```sh
ctest --test-dir build -R 'delta|face_changes' --output-on-failure
./out/zerix-cli delta examples/housing.zasm 1 labs/caliper/example/housing-3.step 1 0.05
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --delta delta.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --delta-sheet delta-sheet.png
```

The `face_changes` test covers reversed cylinder axes, ambiguous pairs and STEP round trips. The `delta` test checks volume balances for matching, shifted and drilled parts. The `agent-delta` and `delta-ui` tests exercise the command and desktop interfaces.

## Check the CAD caliper

Open **File → Examples → Sensor housing**, press **Ctrl+Alt+M** and select faces 12 and 24 on component 1. The [caliper](caliper.md) should return a 2 mm gap and coincident axes. Compare the desktop result with the CLI. The `caliper` test also checks trimmed planes, placements, tolerances and report exports. `agent-caliper` exercises the file tools and `caliper-ui` checks the desktop workflow.

```sh
ctest --test-dir build -R caliper --output-on-failure
./out/zerix-cli faces examples/housing.zasm 1
./out/zerix-cli caliper examples/housing.zasm 1 12 1 24 2 0.05
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --caliper caliper.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --caliper-sheet caliper-sheet.png
```

## Check wall thickness and parameter comparison

The `wall` test uses a plate with known dimensions, a hollow tube, shared edges and unresolved rays. `wall_variants` checks valid and invalid sizes in the same comparison. `agent-wall` exercises the CLI and file tools. `wall-ui` runs the thickness and size comparison dialogs. The live MCP suite checks the open model and optional image separately.

```sh
ctest --test-dir build -R wall --output-on-failure
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --surface-wall surface-wall.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --surface-sizes surface-sizes.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --wall wall.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --wall-sizes wall-sizes.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --wall-sheet wall-sheet.png
```

For an interactive check, open **File → Examples → Sensor housing** and press **Ctrl+Alt+W**. Keep the 3–7 mm interval and pick the recessed outer wall. Compare the minimum with `./out/zerix-cli wall examples/housing.zasm 1 3 7`. In **Compare sizes…**, change `wall` from 2 to 3.5 mm and verify that **Ctrl+Z** restores the original assembly. Repeat the comparison with **CAD surfaces** and a 3 mm trial. The trial inherits the sampling method. At the lower bound, check for a 3.000 mm sample in range. The native `surface_wall` test exercises this branch of the geometry kernel. See [the measured results](wall.md).

## Check mold draft and the review sheet

Run these commands from the source directory after building and installing the application. The native `draft` tests cover known areas, transformed geometry and self-occlusion. `agent-draft` exercises both file tools, the CLI and the MCP protocol. `draft-ui` runs the desktop check with Qt's offscreen platform. The live suite separately verifies inspection of an open assembly and its PNG response.

```sh
ctest --test-dir build -R draft --output-on-failure
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --draft draft.png
QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --draft-sheet draft-sheet.png
```

For an interactive check, open **File → Examples → Panel grommet** and press **Ctrl+Alt+D**. Pick a red shoulder inside the groove and change the pull direction. Compare the surface areas in **Export…** with the CLI output from `./out/zerix-cli draft examples/mold.zasm 1 0 0 1 3` after restoring the Z direction and 3° threshold. See the [walkthrough](draft.md) for a parameter change that exposes a shallow wall.

## Startup animation

A normal launch without arguments plays the silent five-second intro. The animation uses the orange Z and cyan triangle from the [Zerix icon](../assets/zerix.svg). The installed player reads `assets/zerix-intro.mjpg` and its frame offsets in `assets/zerix-intro.json`. Keep both files in the `assets/` directory next to the executable. Qt's JPEG image plugin decodes the frames. The Windows package includes `imageformats/qjpeg.dll` and its dependencies. The standalone MP4 is a separate Full HD download at 60 fps. The [motion project](https://github.com/amincugem3-tech/zirex/tree/v0.16.0-alpha.16/motion/intro) includes the source geometry, camera and render scripts. Qt creates the hidden editor, menus and tools while the film plays. It lays out the empty viewport and prepares the first frame before displaying the editor. A change of screen scale or viewport size invalidates the prepared image. If the user skips before preparation finishes, a compact activity indicator replaces the film until the editor is ready. The editor takes input during a 185 ms dissolve from the final frame.

Run these checks from the repository root after installing the application.

```sh
python3 tests/intro.py ./out/assets
QT_QPA_PLATFORM=offscreen ./out/Zerix --test-intro
```

To export the example review sheet without navigating menus, use `QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --cameras camera-sheet.png`.

The desktop check decodes all 150 frames, plays the movie, tries keyboard and mouse shortcuts, and checks missing and invalid input. It then checks that the empty assembly window was prepared during the film and opens after both full playback and an early Escape. To save a still from the player, run `QT_QPA_PLATFORM=offscreen ./out/Zerix --screenshot --intro intro.png`.

For a manual check, run `./out/Zerix` and press Esc or Space during playback. A click also skips the current play. In either editor, use **Help → Replay intro** to watch it again. The **Help → Show intro at startup** checkbox controls future launches. Windows users with animation effects disabled can still replay it manually.

Pass `--no-intro` for a single launch without playback. Opening a project path, launching a test or taking a screenshot skips the startup animation. The CLI and agent operate independently of the desktop intro.

## AI tools and compatibility

With Python 3.9 or later, native CTest also runs the tool contract and parametric design suites. The manifest in `schemas/tools-v1.json` is compared to the executable. Regenerate it with `./out/zerix-agent tools | python3 -m json.tool --no-ensure-ascii --sort-keys --indent 2 > schemas/tools-v1.json` and review any compatibility changes. The MCP and renderer checks below use the installed side-by-side binaries and bundled scripts. For the official client test use the Python MCP package (tested with 1.29.0). The server itself is native C++.

```sh
python3 tests/agent_contract.py ./out/zerix-agent
python3 tests/design_agent.py ./out/zerix-agent
python3 tests/agent_sections.py ./out/zerix-agent ./out/zerix-cli
python3 tests/agent_fit.py ./out/zerix-agent ./out/zerix-cli
python3 tests/agent_delta.py ./out/zerix-agent ./out/zerix-cli
python3 tests/agent_caliper.py ./out/zerix-agent ./out/zerix-cli
python3 tests/agent_wall.py ./out/zerix-agent ./out/zerix-cli
python3 tests/agent_draft.py ./out/zerix-agent ./out/zerix-cli
python3 tests/agent_cuts.py ./out/zerix-agent
python3 tests/agent_parameters.py ./out/zerix-agent
python3 tests/agent_operations.py ./out/zerix-agent --freecad /usr/bin/freecadcmd
python3 tests/agent_render.py ./out/zerix-agent --blender /usr/bin/blender
python3 tests/mcp_client.py ./out/zerix-agent --blender /usr/bin/blender
python3 tests/live_mcp.py ./out/Zerix ./out/zerix-agent
```

The live integration suite launches a temporary assembly window using the offscreen Qt platform. It checks read access, proposal review, editing, simultaneous clients, history, expiring sessions, patterns, evaluating several candidates, applying linked dimensions and restoring the previous formulas. The live manifest can be regenerated without a running editor with `./out/zerix-agent --live 00000000000000000000000000000000 tools | python3 -m json.tool --no-ensure-ascii --sort-keys --indent 2 > schemas/tools-live-v1.json`. This placeholder is only for schema discovery.

See [automation and file permissions](ai.md) for the stdio, batch and Python entry points.

## Additional checks

The reference run used Blender 4.3.2, FreeCADCmd 1.0.0, OpenSCAD 2021.01, lib3mf 2.5.0 and ezdxf at the catalog revision. Install the optional applications on PATH. Use a Python environment with ezdxf and lib3mf installed.

```sh
python3 sources/fetch.py check
python3 tests/cli.py ./out/zerix-cli
python3 tests/assembly_cli.py ./out/zerix-cli
python3 tests/joints.py ./out/zerix-cli
python3 tests/travel.py ./out/zerix-cli
python3 tests/mass.py ./out/zerix-cli
python3 tests/parametric.py ./out/zerix-cli
python3 tests/clash.py ./out/zerix-cli
python3 tests/section_exports.py ./out/zerix-cli
python3 tests/cut_layout.py ./out/zerix-cli
python3 tests/profile_dxf.py ./out/zerix-cli
python3 tests/drawing.py ./out/zerix-cli
python3 tests/three_mf.py ./out/zerix-cli
python3 tests/openscad.py ./out/zerix-cli
ZIREX_CLI="$PWD/out/zerix-cli" FREECAD_CMD=/usr/bin/freecadcmd python3 tests/freecad/test_transfer.py -v
QT_QPA_PLATFORM=offscreen ./out/Zerix --self-test /usr/bin/freecadcmd
python3 tests/blender/test_studio.py -v
python3 tests/scene.py ./out/zerix-cli
```

Run `ctest --test-dir build -R audit --output-on-failure` to check multi-pair motion analysis, agent workflows and the [interactive report](../labs/audit/index.html). Compare the first hit in moving-only mode with the initial contact included by the all-pairs scope. [Reference cases](audit.md) include cross-group selection and a limited measurement budget.

Run `ctest --test-dir build -R guard --output-on-failure` to exercise first-breach search, the agent workflow and the fast slider. With Playwright and Chromium, use `python3 -B tests/guard_lab.py ./out/zerix-cli --browser /usr/bin/chromium`. To refresh the offline example, run `python3 -B labs/guard/build.py ./out/zerix-cli` and review its embedded data.

Run `ZERIX_SWEEP_STRESS=1 ctest --test-dir build -R sweep --output-on-failure` to include the event-cap test. The sweep suites cover static cross-checks, report exports, a six-height fixture study and browser-independent validation. With Playwright installed, run `python3 -B tests/sweep_report.py ./out/zerix-agent --browser /usr/bin/chromium` to test browser interaction. Install the editor and CLI in the same folder because Motion scan runs its snapshot in the CLI process.

CTest exercises B-rep sections and section studies, ordered cuts, linked sketches, the constraint solver, revolved sections, three-section lofts, geometry, mechanical features, placement, document history, the single-part CLI workflow and both desktop environments. The desktop checks run with the offscreen Qt plugin. To isolate the assembly and sketch checks, run `QT_QPA_PLATFORM=offscreen ./out/Zerix --test-assembly`. Additional Python tests cover invalid dimensions, stale proposals, STEP round trips, parent and hole references, nested motion, sampled contact, mass and inertia, Boolean operations, independent DXF and 3MF readers, live dimensional changes in OpenSCAD and FreeCAD, and single-part and multi-object Blender output. See [the validation record](validation.md) for tested configurations and limitations.

## Host contract

Use [the CLI](cli.md) without a desktop session. For an assembly, use the [assembly commands](assembly.md) to inspect components, compare a pair or generate a drawing and parts list. The proposal interface applies only to single-part projects. A proposal reports expected changes and never writes to the original. The host should keep track of the exact file and revision and request user review. The schema covers a single parameter change. Import of STEP preserves solids without reconstructing the original design history.

## Motion and mesh checks

The meshoptimizer subset is included in `vendor/meshoptimizer`. Verify the pinned files against its `NOTICE.txt`. CTest runs the independent GLB parser without requiring a graphics application. To evaluate the animation in an installed Blender as well, run `python3 -B tests/motion_glb.py build/zerix-cli --blender /usr/bin/blender`. To rebuild both packaged examples, use a fresh workspace and `build/zerix-agent --workspace ./clips batch < examples/motion-job.json`.

## Sheet metal checks

CTest includes the folded-solid and STEP tests, drawing writers and the agent workflow. With ezdxf and the Python MCP client installed, run the independent readers and live integration checks from the repository root. Replace the build folder as needed.

```sh
python3 -B tests/sheet_dxf.py build/zerix-cli
python3 -B tests/live_mcp.py build/Zerix build/zerix-agent
QT_QPA_PLATFORM=offscreen build/Zerix --screenshot --sheet sheet-preview.png
```

The [sheet workbench](sheet-metal.md) uses the same OCCT solids as the assembly editor. K affects the neutral-axis development. Folded solids retain a fixed gauge and use the mid-thickness radius for volume. Validate material and tooling assumptions independently.
