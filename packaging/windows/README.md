# Building the portable package for Windows x64

Zerix 0.27 targets Windows 10 22H2 and Windows 11 on x64. The packaging
checks use Wine 10 on Linux. Native testing on each Windows version is
still pending. The application can use a native dark title bar when
supported by Windows. A standard caption is the fallback on older builds.

Run these commands from a checkout of the matching Zerix revision. The host
is Debian 13 on x86-64. The target uses the Windows Universal C Runtime.
Use a new, private build directory outside the checkout, with a path free
of spaces. Allow several GiB for downloaded archives and the toolchain.
The build needs HTTPS access to Debian, MSYS2, FFmpeg and OSGeo mirrors.

Install host prerequisites once with a system package manager. On Debian,
the following command requires administrator privileges.

```sh
apt-get install build-essential cmake python3 curl ca-certificates xz-utils zstd \
    perl pkg-config file libisl23 libmpc3 libmpfr6 libgmp10 zlib1g libzstd1
```

As a regular user, run

```sh
export WIN_HOME="$(mktemp -d)"
echo "$WIN_HOME"
JOBS=2 bash packaging/windows/build.sh all
(cd "$WIN_HOME/dist" && sha256sum -c Zerix-windows-x64.zip.sha256)
(cd "$WIN_HOME/dist/Zerix" && sha256sum -c SHA256SUMS.txt)
```

Keep the path printed above. In the same environment, use
`JOBS=2 bash packaging/windows/build.sh rebuild` for changes to Zerix
alone. It reuses the toolchain, Qt, Open CASCADE, FFmpeg and TIFF. Use a
fresh directory and `all` after changing those inputs. The build replaces
previous package outputs in `$WIN_HOME/dist`.

## What the scripts do

1. `prepare.py` downloads the inputs in `dependencies.lock.json`, checks each
   SHA-256 including cached files, and extracts them under `$WIN_HOME`.
   Debian packages provide the MinGW-w64 UCRT cross compiler, binutils and
   Ninja. MSYS2 UCRT64 packages provide Qt 6, OCCT, SQLite and DLL dependencies.
2. `build.sh` builds shared FFmpeg and libtiff from the locked release sources.
   FFmpeg uses a reduced image configuration with networking disabled. Its
   GPL and nonfree configurations are disabled. The TIFF build disables
   optional external codecs. Exact flags are in the script.
3. CMake builds Zerix in Release mode with `toolchain.cmake`. The reference
   host used CMake 3.31.6. Build times, timestamps, paths and host tools can
   vary, so compare functional results across rebuilds.
4. `package.py` installs the executables and data into a staging directory
   and checks all 150 frame boundaries and dimensions in the indexed Motion
   JPEG startup clip. It adds the Windows and offscreen Qt platform plugins
   and the JPEG image plugin, then checks PE x64 imports recursively with
   objdump. Unknown DLL providers fail packaging.
   It copies OCCT data, notices and recipes, hashes the contents, and checks
   the final archive CRCs. Optional services and dynamically loaded features
   need separate runtime tests. Blender and FreeCADCmd are separate installations. The
   package includes the integration scripts only.

For the [studio workspace](../../docs/studio.md), confirm that a normal launch
opens an empty assembly. Dismiss the start panel with **Empty workspace**
and add a plate using **Insert → Plate**. **Ctrl+Z** returns to the empty
scene and **Ctrl+Y** restores the part. After saving or discarding the
test design, use **Ctrl+N** for another blank assembly. Press **F3** and
search for **Twin gear drive**, or open **File → Examples → Twin gear drive**
to load that example. Test toolbar overflow, panel resizing and **Ctrl+Space**
at 100%, 125% and 150% display scaling. The light appearance is available
with `Zerix.exe --no-intro --classic`.

For the [shaft and bore fit study](../../docs/fit.md), verify the package
contains `examples/fit-settings.json`, `examples/fit-job.json` and
`labs/fit/example/index.html`. Open **File → Examples → Shaft and housing** and press
**Ctrl+Alt+F**. Choose bore 2 and shaft 1. Confirm a 0.15 mm nominal radial
gap. Apply **Use example** and check the lower bound of 0.12906 mm against
the requested 0.13 mm. Reset the assumptions and check the original gap.

For [revision comparison](../../docs/delta.md), check that the package
contains `docs/delta.md`, `examples/delta-job.json` and the interactive
`labs/delta/example/index.html`. Open `labs/caliper/example/housing-3.zasm`,
press **Ctrl+Alt+R** and choose `examples/housing.zasm` as the reference.
The recessed diameter grows from 52 to 54 mm. Check **Changes only**, then
select **Added** and export that region as STEP.

The [face caliper](../../docs/caliper.md) uses `examples/housing.zasm`. Verify
that `docs/caliper.md` and `examples/caliper-job.json` are installed. Open the
housing in the assembly editor, press **Ctrl+Alt+M** and check faces 12 and 24.
The unmodified part should measure 2 mm. Press **Ctrl+Alt+W**, select
**CAD surfaces** and compare the 3 mm trial with **Display mesh**.

The [wall thickness exercise](../../docs/wall.md) uses `examples/housing.zasm`
and `examples/wall-job.json`. Check that the archive includes `docs/wall.md`,
`docs/wall.png`, `docs/wall-sizes.png` and `docs/wall-sheet.png`. Open the [interactive housing study](../../labs/housing/README.md)
at `labs/housing/example/index.html` offline. Select each of the four sizes
and confirm that the cross section, mass and minimum sample change.
Check both STEP and GLB links, then open the two ZASM files in Zerix.

Keep `examples/mold.zasm`, `examples/draft-job.json`, `docs/draft.md`,
`docs/draft.png` and `docs/draft-sheet.png` in the archive alongside
`START.html`. The [draft walkthrough](../../docs/draft.md) uses the bundled
OCCT and Qt libraries. It needs no separate viewer.

The desktop reads `assets/zerix-intro.json` and `assets/zerix-intro.mjpg`
using `imageformats/qjpeg.dll` and `libjpeg-8.dll`. The 5-second silent
clip runs at 30 fps. Playback needs no separate video player. To verify
each decoded frame and packet offset independently, run this optional
check from the source checkout on a host with FFprobe.

```sh
python3 tests/intro.py "$WIN_HOME/dist/Zerix/assets" --ffprobe /usr/bin/ffprobe
```

## Testing on Windows

Compare the archive hash with the value published by your distributor.
Extract the entire ZIP into a writable directory and keep the layout intact.
Use PowerShell from the download directory.

```powershell
Get-FileHash .\Zerix-windows-x64.zip -Algorithm SHA256
Expand-Archive .\Zerix-windows-x64.zip -DestinationPath .\ZerixTest
Set-Location .\ZerixTest\Zerix
.\zerix-cli.exe self-test
if ($LASTEXITCODE -ne 0) { throw "CLI check failed" }
$env:QT_QPA_PLATFORM = 'offscreen'
$check = Start-Process .\Zerix.exe -ArgumentList '--self-test' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Desktop check failed" }
$check = Start-Process .\Zerix.exe -ArgumentList '--test-studio' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Studio workspace check failed" }
$check = Start-Process .\Zerix.exe -ArgumentList '--test-commands' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Command search check failed" }
$check = Start-Process .\Zerix.exe -ArgumentList '--test-intro' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Startup movie check failed" }
$check = Start-Process .\Zerix.exe -ArgumentList '--test-fit' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Fit window check failed" }
$check = Start-Process .\Zerix.exe -ArgumentList '--test-fit-study' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Fit study check failed" }
$study = .\zerix-cli.exe fit-study .\examples\parameters.zasm .\examples\fit-study.json | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or $study.eligibleCount -ne 3 -or $study.nearestIndex -ne 3 -or $study.balancedIndex -ne 4) {
    throw "Fit study selection failed"
}
$check = Start-Process .\Zerix.exe -ArgumentList '--test-fit-window' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Thermal map check failed" }
$map = .\zerix-cli.exe fit-window .\examples\parameters.zasm 2 7 1 2 --settings .\examples\window-settings.json | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or -not $map.ok -or $map.recommendedChangeUm -ne 14) {
    throw "Diameter step check failed"
}
$fit = .\zerix-cli.exe fit .\examples\parameters.zasm 2 7 1 2 --settings .\examples\fit-settings.json | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or -not $fit.ok -or $fit.meetsRequirement -or
    [Math]::Abs($fit.minRadialMm - 0.1290596) -gt 1e-7) {
    throw "Bearing clearance check failed"
}
$check = Start-Process .\Zerix.exe -ArgumentList '--test-delta' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Revision dialog check failed" }
$d = .\zerix-cli.exe delta .\examples\housing.zasm 1 .\labs\caliper\example\housing-3.step 1 0.05 | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or !$d.ok -or $d.changes.outsideCount -ne 1 -or
    $d.relation -ne 'added' -or [math]::Abs($d.addedMm3 - 3497.639821) -gt 0.0001) {
    throw "Housing revision check failed"
}
$check = Start-Process .\Zerix.exe -ArgumentList '--test-caliper' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Caliper dialog check failed" }
$gap = .\zerix-cli.exe caliper .\examples\housing.zasm 1 12 1 24 2 0.05 | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or !$gap.ok -or !$gap.withinTolerance) {
    throw "Housing caliper check failed"
}
$cad = .\zerix-cli.exe wall .\examples\housing.zasm 1 3 7 --surface | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or !$cad.ok -or $cad.mode -ne 'surface' -or [math]::Abs($cad.minMm - 2) -gt 0.00001) {
    throw "CAD surface check failed"
}

$check = Start-Process .\Zerix.exe -ArgumentList '--test-wall' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Wall thickness dialog check failed" }
$wall = .\zerix-cli.exe wall .\examples\housing.zasm 1 3 7 | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or !$wall.ok -or $wall.thinMm2 -le 0 -or $wall.unresolvedMm2 -le 0) {
    throw "Housing wall check failed"
}
$check = Start-Process .\Zerix.exe -ArgumentList '--test-draft' -Wait -PassThru
if ($check.ExitCode -ne 0) { throw "Draft dialog check failed" }
$draft = .\zerix-cli.exe draft .\examples\mold.zasm 1 0 0 1 3 | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or !$draft.ok -or $draft.blockedMm2 -le 0 -or $draft.shallowMm2 -le 0) {
    throw "Grommet draft check failed"
}
$check = Start-Process .\Zerix.exe -ArgumentList '--test-assembly' -Wait -PassThru
Remove-Item Env:QT_QPA_PLATFORM
if ($check.ExitCode -ne 0) { throw "Assembly check failed" }
.\Zerix.exe
```

Also exercise interactive rendering, STEP export and reopening a saved
project on a clean Windows machine. The scripts produce unsigned binaries.
A hash checks file integrity. Authenticate the hash or archive through a
trusted distribution channel.

## Source and redistribution checklist

* Keep the complete `licenses` directory. It contains per-library notices,
  Qt license texts and its upstream SPDX inventory, the actual DLL provider
  map in `packages.json`, source locations in `SOURCES.txt`, and the Windows
  build recipes. Use the complete Zerix checkout to rebuild the application.
* Publish the matching library sources, including patches and build scripts,
  alongside the binary downloads and keep them available for the required
  periods. Check the source contents and the applicable licenses before
  redistribution. A link to an upstream server can expire.
* Preserve users' ability to replace compatible shared libraries and debug
  their changes. Keep the OCCT, Qt, FreeImage, FFmpeg and other notices in
  the distribution. Check any future codec or linkage changes for new
  obligations. Apply code signing separately if needed and regenerate hashes
  after any changes to the archive.

To prepare the matching DLL source downloads for a distributor, run the
following commands on the build host with Python 3.11 or newer. This step
is independent of the application build. It fetches 36 distinct archives
(about 620 MB) and verifies them against the source SHA-256 values in the
lock. It does not publish anything.

```sh
python3 packaging/windows/prepare.py --sources-only
(cd "$WIN_HOME/sources" && sha256sum -c SHA256SUMS.txt)
```

Include the source downloads and their checksums with the matching
revision of the application, recipes and notices. SDK build tools are
separate from the DLL sources. Document any downstream modifications.
