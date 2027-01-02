# Zerix CLI for desktop and Zenix integration

`zerix-cli` builds and measures parts locally. It uses the same parametric document and OCCT geometry as the desktop editor. No Blender installation, display, network or model key is needed for these commands.

For general AI integration, use [zerix-agent](ai.md). Its JSON tool descriptions and Python adapters are shared with the MCP server. The commands below target zerix-cli.

## Assembly commands in 0.27.0

Assembly projects use `.zasm`. A Sheet requires `zirex.assembly/4` (Zerix 0.10+). Machined parts, linked constraints and components with over 20 bindings require `zirex.assembly/3` (Zerix 0.8+). Other assemblies with parameters or links retain `zirex.assembly/2` (0.7+). Plain assemblies retain `zirex.assembly/1`. Run these PowerShell commands in the application folder. Use a new filename for each output. The [assembly walkthrough](assembly.md) describes the examples and the desktop controls.

```powershell
$zx = (Resolve-Path .\zerix-cli.exe).Path
& $zx assembly sample shuttle shuttle.zasm
& $zx assembly audit shuttle.zasm default moving 0 0.1 512 8192 moving.json
& $zx assembly audit .\examples\shuttle.zasm .\examples\shuttle.zmotion "2,4:3,5" 0 0.1 512 8192 groups.json
& $zx assembly guard .\examples\dash.zasm .\examples\dash.zmotion 2 3 0 0.1 512 dash-result.json
& $zx assembly sample dash dash.zasm
& $zx assembly guard dash.zasm default 2 3 0 0.1 512 dash-guard.json
& $zx assembly sample fixture fixture.zasm
& $zx assembly sequence fixture.zasm default transfer.zmotion
& $zx assembly sweep fixture.zasm transfer.zmotion 41 4 before.json
& $zx assembly configure fixture.zasm divider 42 lower.zasm
& $zx assembly sweep lower.zasm transfer.zmotion 41 4 after.csv
& $zx assembly sample sheet rail.zasm
& $zx assembly unfold rail.zasm 1 flat.dxf
& $zx assembly calibrate rail.zasm 1 185.5
& $zx assembly section examples/machining.zasm Z 8 0 assembly.svg
& $zx assembly section examples/machining.zasm Z 8 1 plate.dxf
& $zx assembly sections examples/machining.zasm Z 16 1 thickness.csv
& $zx assembly sample machining plate.zasm
& $zx assembly configure plate.zasm span 144 wide.zasm
& $zx assembly layout wide.zasm 1 operations.dxf
& $zx assembly sample stage linear.zasm
& $zx assembly study linear.zasm 6 6 5 12
& $zx assembly joint linear.zasm 6 100 contact.zasm
& $zx assembly mass contact.zasm
& $zx assembly sample duct duct.step
& $zx assembly sample drive drive.zasm
& $zx inspect drive.zasm
& $zx assembly pair drive.zasm 3 6
& $zx convert drive.zasm drive.csv
& $zx convert drive.zasm drive.svg
& $zx convert drive.zasm drive.glb
```

| Command | Result |
| --- | --- |
| `assembly sample NAME OUTPUT` | Generate a built-in `drive`, `flange`, `bearing`, `bracket`, `stage`, `duct`, `parameters`, `machining`, `sheet`, `robot`, `fixture`, `dash`, `shuttle`, `mold` or `housing` model as an assembly or export file |
| `assembly configure INPUT NAME VALUE [NAME VALUE ...] OUTPUT.zasm` | Change independent [named dimensions](parameters.md) once each, evaluate all formulas and save a new assembly. Try `assembly configure examples/parameters.zasm shaft_d 28 clearance 0.2 wide.zasm` |
| `assembly inspect INPUT` | Dimensions, solids, faces, sum of component volumes, estimated mass and individual part records |
| `assembly pair INPUT A B` | Minimum gap in mm, overlap in mm³ and state at the design positions |
| `assembly scan INPUT [LIMIT_MM]` | [Scan all pairs](clash.md) at rest. The default clearance limit is 0.2 mm. Require `ok` and `complete` before using the result |
| `assembly joint INPUT ID VALUE OUTPUT.zasm` | Set a [hinge or slider](joints.md) in a new assembly. Use degrees for a hinge or millimetres for a slider, within the inclusive limits |
| `assembly study INPUT JOINT MOVING FIXED SAMPLES` | [Sample a joint](travel.md) at 2–61 equally spaced positions, including both limits. MOVING must be the joint or its descendant. FIXED must lie outside that branch. Collisions between samples can be missed |
| `assembly mass INPUT` | [Mass properties](mass.md) with per-part centres, total mass in g, global centre in mm, inertia tensor at that centre and sorted principal moments in g·mm² |
| `assembly dimension INPUT ID RULE VALUE OUTPUT.zasm` | [Drive a dimension](sketch.md) in a Sketch or Lathe profile. Both part ID and rule number start at one. Use the rule order in the latest inspect result |
| `assembly section INPUT AXIS OFFSET_MM ID [OUTPUT]` | [Intersect placed solids](sections.md) with a world X, Y or Z plane at the signed coordinate. Use ID 0 for all components. Optional .dxf, .svg, .csv or .json with contours |
| `assembly sections INPUT AXIS SAMPLES ID [OUTPUT]` | Sample 2–61 equally spaced bin midpoints over the chosen extent. Optional .csv or .json. The signed volume error compares the midpoint sum with the B-rep volume. Thin features may be missed |
| `assembly sequence INPUT CLIP [OUTPUT]` | Read [joint tracks](sequence.md), save a new `.zmotion` or export animated `.glb`. CLIP is `default` or a `.zmotion` file. |
| `assembly sequence INPUT CLIP TIME OUTPUT.zasm` | Freeze all joints at TIME in seconds as an editable assembly. |
| `assembly sequence INPUT CLIP trace ID SAMPLES [OTHER] [OUTPUT.csv]` | Trace the component origin at 2–121 instants and optionally measure pair clearance. Intervening collisions can be missed. |
| `assembly sweep INPUT CLIP SAMPLES CLEARANCE_MM [REPORT]` | [Check every pair in motion](sweep.md) at 2–121 evenly spaced instants, including both endpoints. Use `default` or a `.zmotion` file and a near threshold of 0–1000 mm. Optionally save a new `.csv` event list or `.json` report. |
| `assembly audit INPUT CLIP SCOPE CLEARANCE_MM TOLERANCE_MS PAIR_BUDGET BUDGET [REPORT.json]` | [Find the earliest breach](audit.md) for `moving` pairs, `all` pairs or two disjoint groups of part IDs such as `"2,4:3,5"`. Use `default` or a matching `.zmotion` file. Set a 0–1000 mm threshold, target bracket width of 0.01–100 ms, 8–4096 measurements per pair and 8–100000 total. Choose a new JSON file for export. |
| `assembly guard INPUT CLIP A B CLEARANCE_MM TOLERANCE_MS BUDGET [REPORT.json]` | [Locate the first clearance breach](guard.md) for two distinct one-based part IDs. Use `default` or a matching `.zmotion` file. Set a 0–1000 mm threshold, a target bracket width of 0.01–100 ms and a budget of 8–4096 solid measurements. The optional JSON output must be a new file. |
| `assembly motion INPUT JOINT SECONDS once/loop OUTPUT.glb` | Export one [animated joint](motion.md) and its descendants. Use `once` or `loop` and 0.1–120 s for the entire clip, including a return trip for `loop`. The rest of the scene stays fixed. |
| `assembly unfold INPUT ID [OUTPUT]` | Develop one [Sheet](sheet-metal.md) in local coordinates. Optional full-scale DXF in mm, A4 SVG or CSV schedule. Marking lines belong on separate layers. |
| `assembly calibrate INPUT ID BLANK_MM` | Calculate one effective K-factor and schedule for a measured test blank, leaving the input unchanged. Apply the result using `zerix_edit` on a copy. |
| `assembly layout INPUT ID OUTPUT.dxf` | Export [stock and active operations](machining.md) as nominal local XY contours on separate layers, in mm. Requires a Plate or extruded Sketch with an active cut. Excludes assembly transforms, suppression and cutter compensation |
| `assembly profile INPUT ID OFFSET_MM OUTPUT.dxf` | Export a [local DXF contour](profile.md). Use zero for the original, positive for outward and negative for inward offsets |
| `assembly boolean INPUT A B OP OUTPUT` | Apply `cut`, `fuse` or `common` to two solids and export the result, for example to STEP. For `cut`, the result is A minus B |
| `assembly convert INPUT OUTPUT` | Save an assembly copy or export STEP, STL, 3MF, SVG, CSV or GLB |

The shorter `inspect` and `convert` commands recognize `.zasm` files. Use the one-based component IDs reported by `inspect` for A and B. The JSON file's internal parent and hole indices start at zero. A parent of −1 means world. The CSV lists one row per component with one-based IDs and world parent 0. For mass and volume totals, intersecting regions count once per component. The pair check reports a static configuration. Use `assembly sweep` to check all pairs at regular times, or `assembly guard` to search between motion keys for one pair.

The `zerix.audit/1` report contains one row per selected pair. In `moving` mode, only pairs with a nonconstant joint track affecting exactly one of the two bodies are included. `all` includes fixed contacts, which can produce a first hit at time zero. `"2,4:3,5"` tests each part in the first group against each part in the second, including stationary pairs. On the twin shuttle this selects four pairs. Parts 4 and 5 meet at about 0.302 s, before 2 and 3 at 0.602 s.

`firstA` and `firstB` identify the earliest observed breach. `possibleFrom` and `firstHit` are in seconds, `bracketMs` in milliseconds. Use `resolved` for the earliest result and `complete` to check whether every selected pair was resolved. A measured hit can coexist with unresolved rows. Only infer all selected pairs are clear when `selected > 0`, `status == "Clear"` and `complete == true`. A row marked `Skipped` was left unmeasured. Try a narrower scope or a larger budget. Open an exported report locally with [the viewer](../labs/audit/index.html).

The `zerix.guard/1` report uses `status` to distinguish `Clear`, `Violation` and `Unresolved`. `Clear` supplies a conservative gap lower bound in `lowerBoundMm` for the entire clip under the rigid motion model and geometry tolerances. `Violation` records a measured breach at `firstHit` in seconds. Its onset is bracketed by `possibleFrom` and `firstHit`. If `resolved` is false, `bracketMs` exceeds the requested time tolerance. Later violations may be unexamined. `Unresolved` means the search could neither exclude nor observe a breach. If `exhausted` is true, retry with a higher budget. A successful command can return any of the three outcomes.

In the fixture example, `interferences` falls from 16 to 0 when you lower the divider. Each pair counts once per affected sample. The four original interference events group consecutive observations by pair and state. The revised jaws still pass within 3 mm of the divider, which triggers `Near` at the 4 mm setting. Inspect `complete` and `errors` for failed measurements. If `truncated` is true, the event list only contains the first 2,000 prioritized entries. `frames` and `eventCount` still cover the entire scan. A clean report cannot rule out collisions between samples.

Use one-based joint and component IDs for all commands. Check the process exit code and `ok` before using any data. A failed geometry check has an unknown result. The study returns `rows` with `value`, `state`, `gapMm` and `overlapMm3`. The joint command creates a new file without changing the saved input. Open assemblies with joints or lofts in version 0.4 or newer.

The sketch or lathe record in `parts` includes the solved `points`, `constraints`, `dof` and `redundant`. Each constraint uses zero-based vertex indices `a` and `b`. A fixed coordinate repeats its index. Delta dimensions use B minus A. Edit a new copy of the input and keep the original until the host approves it. Version 0.2 does not preserve this metadata on save.

## Check shaft and bore fits

Use `fits INPUT.zasm [OUT.json]` to find eligible pairs in the saved pose. Choose a pair from `pairs` and pass its four one-based IDs to `fit INPUT.zasm HOLE_ID HOLE_FACE SHAFT_ID SHAFT_FACE [--settings FILE.json] [OUT.csv|OUT.json]`. Re-run the scan after changing the assembly. These commands expect different components. To inspect imported STEP geometry, put each member in its own assembly component.

```powershell
$assembly = '.\examples\parameters.zasm'
$limits = '.\examples\fit-settings.json'
$scan = & $zx fits $assembly pairs.json | ConvertFrom-Json
$p = $scan.pairs | Where-Object { $_.holeId -eq 2 -and $_.shaftId -eq 1 } | Select-Object -First 1
if (-not $p) { throw 'Expected bearing pair missing' }
$r = & $zx fit $assembly $p.holeId $p.holeFace $p.shaftId $p.shaftFace --settings $limits ramp.csv | ConvertFrom-Json
$r | Select-Object nominalRadialMm, minRadialMm, maxRadialMm, marginMm, fit, meetsSweepRequirement
```

The [settings file](../examples/fit-settings.json) is a JSON object up to 64 KiB. Omitted values default to zero. Low and high deviations are signed diameter limits in micrometres. Temperatures are changes in °C from the reference state, expansion coefficients are in ppm/K, and the required one-sided gap is in mm. At each step, the lower gap uses the smallest expanded bore and largest expanded shaft. Subtract the axis offset after halving the diameter difference.

In this example, the nominal radial gap is 0.15 mm. With manufacturing limits applied, the lower bound falls from 0.135 mm at reference temperature to 0.1290596 mm at the operating point. The gap stays positive but misses the 0.13 mm requirement. The CSV contains 21 samples. The JSON result also reports the analytical crossing along the proportional temperature ramp and the minimum bore diameter increase at reference temperature under the stated assumptions.

A scan accepts up to 16,384 faces, one million potential bore and shaft combinations, and 1,024 returned pairs. For a larger model, restrict the component IDs with the [file tools](ai.md#fit).

The scan looks for complete cylindrical bands with parallel axes, positive axial overlap exceeding 10⁻⁷ mm, diameter difference at most 25% of the smaller diameter and axis separation at most 10% of that diameter. Check `skippedCylinders` and inspect the [fit study limits](fit.md). Partial faces, split surfaces and interrupted bores may be absent from the result. The model assumes uniform free expansion with fixed axis positions. It does not evaluate deformation, surface finish, shape errors or loading.

## Check independent temperature ranges

Use `fit-window INPUT.zasm HOLE_ID HOLE_FACE SHAFT_ID SHAFT_FACE --settings FILE.json [OUT.csv|OUT.json]` for [two-sided limits](fit-window.md). The settings file must provide `maximumRadialMm`. The two start values default to zero. End values are changes from the same reference temperature, not increments from the start. Use signed diameter deviations and positive diameter steps in micrometres.

```powershell
$limits = '.\examples\window-settings.json'
$r = & $zx fit-window .\examples\parameters.zasm 2 7 1 2 --settings $limits corners.csv | ConvertFrom-Json
$r | Select-Object minRadialMm,maxRadialMm,meetsWindow,feasible,stepFeasible,recommendedChangeUm
```

The example needs a 14 µm bore increase with 2 µm steps. A 10 µm step leaves no usable size despite a nonempty continuous interval. Check `stepFeasible` before using a recommendation. Retrieve the pair again after any design edit. The command leaves the assembly unchanged.

## مقایسهٔ طرح‌های شفت و سوراخ

```text
fit-study INPUT.zasm REQUEST.json [OUT.csv|OUT.json]
fit-study-save INPUT.zasm REQUEST.json INDEX OUT.zasm
```

در PowerShell از پوشهٔ اصلی برنامه اجرا کنید. گزارش JSON از خروجی استاندارد خوانده می‌شود و یک نسخهٔ جدولی هم در `variants.csv` ذخیره می‌شود.

```powershell
$zx = (Resolve-Path ./zerix-cli.exe).Path
$src = './examples/parameters.zasm'
$req = './examples/fit-study.json'
$study = & $zx fit-study $src $req variants.csv | ConvertFrom-Json
if ($LASTEXITCODE -eq 0 -and $study.ok -and $study.complete -and $null -ne $study.balancedIndex) {
    & $zx fit-study-save $src $req $study.balancedIndex balanced.zasm
}
```

[درخواست نمونه](../examples/fit-study.json) پنج فیلد `holeId`، `shaftId`، `parameter`، `values` و `settings` دارد. حداکثر اندازهٔ فایل ۶۴ کیبی‌بایت است. ۱ تا ۱۶ مقدار متمایز بر حسب میلی‌متر بدهید. شمارهٔ گزینه از یک شروع می‌شود. در نمونه، ردیف ۴ با مقدار ۰٫۱۵۸ میلی‌متر بیشترین حاشیه را دارد. فرمان ذخیره، ردیف را دوباره می‌سازد و لقی و تداخل را کنترل می‌کند. بین دو فرمان فایل مبنا، درخواست و ترتیب مقادیر را ثابت نگه دارید. خط فرمان هش اجرای قبلی را بررسی نمی‌کند. برای هر خروجی نام تازه انتخاب کنید.

## Compare two revisions

Run `delta INPUT BEFORE_ID CANDIDATE AFTER_ID TOLERANCE_MM [--local] [OUTPUT [added|removed|common]]`. Each input may be a `.zasm`, `.zirex` or STEP file. Choose one component per input. Use ID 1 for a single part. Each side must contain one closed solid with at most 2,048 faces. The [revision guide](delta.md) explains the 3D views and the face matching limits.

```powershell
$a = '.\examples\housing.zasm'
$b = '.\labs\caliper\example\housing-3.step'
$d = & $zx delta $a 1 $b 1 0.05 | ConvertFrom-Json
$d | Select-Object relation, addedMm3, removedMm3, commonMm3, netMm3, changedMm3
$d.changes.rows | Where-Object { $_.outside }
& $zx delta $a 1 $b 1 0.05 dimensions.csv
& $zx delta $a 1 $b 1 0.05 regions.glb
& $zx delta $a 1 $b 1 0.05 extra.step added
& $zx delta .\examples\stage.zasm 2 .\examples\stage.zasm 3 0.05 --local rails.json
```

For the housing, expect 3,497.64 mm³ added and zero removed. The diameter in the recessed section increases by 2 mm. `netMm3` is final volume minus initial volume. `changedMm3` sums added and removed volume, so it can be positive even when net change is zero.

The default frame includes assembly placements. Use `--local` after the tolerance to ignore those placements. The two rails in the last example then coincide. Neither mode performs automatic alignment of STEP coordinates.

Use a tolerance between 0 and 100,000,000 mm. It flags absolute diameter changes, axis offsets or signed plane shifts whose magnitude exceeds the limit, allowing 0.0000001 mm for roundoff. Volumes are independent of this threshold. Review `changes.unmatchedBeforeIds` and `changes.unmatchedAfterIds` separately. A zero `outsideCount` only applies to the matched dimensions.

Use a new path. JSON and CSV store the report. GLB exports a colored scene with all nonempty regions or a single named region. STEP requires one named region. Exporting an empty region fails.

## Measure two CAD faces

Use `faces INPUT ID [FIRST COUNT]` to list a component's trimmed faces in world coordinates. IDs start at 1. A page defaults to 32 entries and accepts 1–64. Use the returned `next` as `FIRST` until it is null. Read the list again after editing the part or reimporting a STEP file. Face numbers refer to the current geometry.

Run `caliper INPUT ID_A FACE_A ID_B FACE_B [NOMINAL_MM TOLERANCE_MM] [OUT.csv|OUT.json]`. Supply both dimensions to check a symmetric tolerance. Each accepts 0 to 100,000,000 mm. The two faces may belong to separate components. Use ID 1 for a single part. For the [sensor housing](caliper.md), the recessed cylindrical wall and bore have diameters of 52 and 48 mm.

```powershell
$zx = (Resolve-Path .\zerix-cli.exe).Path
$page = & $zx faces .\examples\housing.zasm 1 1 32 | ConvertFrom-Json
$page.faces | Where-Object type -eq 'Cylinder' | Select-Object face, diameterMm, areaMm2
$gap = & $zx caliper .\examples\housing.zasm 1 12 1 24 2 0.05 gap.csv | ConvertFrom-Json
$gap | Select-Object distanceMm, axisDistanceMm, deviationMm, withinTolerance
```

The expected result is a 2 mm face gap, zero axis separation and zero deviation. `distanceMm` measures the unsigned minimum over the two trimmed faces. The endpoints `from` and `to` are one such pair in world mm. Contact may give zero. Use the assembly interference tools to check for overlapping volume. `angleDeg` is the smaller angle between plane normals or cylinder axes. `axisDistanceMm` uses infinite axis lines. Inapplicable metrics are null in JSON.

## Measure wall thickness

Run `wall INPUT ID LOWER_MM UPPER_MM [--surface] [OUTPUT]` with `0 < LOWER_MM < UPPER_MM <= 100000`. Select one component in a saved assembly, or ID 1 for a `.zirex`, `.step` or `.stp` file. Bounds are inclusive. This [sensor housing exercise](wall.md) changes the radial wall while holding the bore diameter constant.

```powershell
$zx = (Resolve-Path .\zerix-cli.exe).Path
& $zx assembly sample housing body.zasm
$first = & $zx wall body.zasm 1 3 7 first.csv | ConvertFrom-Json
& $zx assembly configure body.zasm wall 3.5 revised.zasm
$next = & $zx wall revised.zasm 1 3 7 revised.json | ConvertFrom-Json
$first.thinnest
$first, $next | Select-Object minMm, thinPercent, coveragePercent, unresolvedMm2
```

To compare results close to a limit, use a 3 mm trial with the same lower bound.

```powershell
& $zx assembly configure body.zasm wall 3 boundary.zasm
& $zx wall boundary.zasm 1 3 7 | ConvertFrom-Json | Select-Object mode, minMm, thinPercent
& $zx wall boundary.zasm 1 3 7 --surface boundary.json | ConvertFrom-Json | Select-Object mode, minMm, thinPercent
```

The default mesh mode starts each ray at a triangle centre. The `--surface` option starts it at the corresponding UV centroid on the original CAD surface and intersects the trimmed faces of the same component. It accepts up to 25,000 triangles and a triangle count times face count of at most 2,000,000. For this trial the minimum changes from approximately 2.998 to 3.000 mm, and the CAD samples at the lower bound count as in range.

Both methods sample the part. Only the first exit within 45° of its outward normal qualifies. An oblique first hit or a missing exit leaves the sample unresolved. Areas use the mesh. `meanMm` weights accepted distances by area. `thinPercent` and `coveragePercent` use the full surface area as their denominator. A long ray along a flange may span its diameter. Check the endpoints before interpreting the result as a local wall dimension.

Standard output includes the face rows and summary. An optional new `.json` file records the report. A new `.csv` file contains one row per face. When no sample qualifies, the affected distance fields are null in JSON and empty in CSV. `thinnest` records the source face, opposite face, distance and both endpoints in world mm. For multiple values of one named parameter see [wall variants](ai.md#wall).

## Check mold draft

Run `draft INPUT ID DX DY DZ MIN_DEG [OUTPUT]` from the application directory. Select one component by its one-based ID in a saved `.zasm` assembly. Use ID 1 for a native `.zirex` project or a `.step` or `.stp` import. The three vector components define a nonzero direction in world coordinates. Zerix normalizes it and checks both directions. The threshold is inclusive and ranges from 0 to 45 degrees.

```powershell
$zx = (Resolve-Path .\zerix-cli.exe).Path
& $zx assembly sample mold case.zasm
$first = & $zx draft case.zasm 1 0 0 1 3 case.csv | ConvertFrom-Json
& $zx assembly configure case.zasm nose_relief 0.1 low.zasm
$second = & $zx draft low.zasm 1 0 0 1 3 low.json | ConvertFrom-Json
$first, $second | Format-Table shallowMm2, blockedMm2, reviewPercent
```

The [grommet exercise](draft.md) reduces the taper on the inlet. Expect more shallow area while the retaining groove stays blocked. Standard output includes the summary and per-face rows. Choose a new `.csv` file for face rows or `.json` for the full report. `reviewPercent` counts both shallow and blocked areas. Inspect each separately when comparing designs.

The analysis samples the surface normal at each triangle's parametric centre when the CAD surface is available, with a facet normal fallback. Areas come from the mesh. Each triangle above the threshold gets one ray from its centre to check for another surface on this part in the outward pull direction. Narrow obstructions may be missed. Other components are excluded.

## Try a complete part

In PowerShell, open the extracted Windows application directory. Each output must have a new filename in an existing writable directory. Run these examples in a fresh directory or change the output names if they already exist.

```powershell
$zx = (Resolve-Path .\zerix-cli.exe).Path
& $zx version
& $zx self-test
& $zx create plate.zirex --length 80 --width 50 --thickness 10
& $zx inspect plate.zirex
& $zx preview plate.zirex "Set thickness to 12 mm"
& $zx preview plate.zirex "ضخامت را به ۱۲ میلی‌متر برسان"
& $zx convert plate.zirex plate.step
& $zx inspect plate.step
& $zx convert plate.step plate.stl
```

The plate has six faces, a volume of 40,000 mm³ and a surface area of 10,600 mm². The proposed change increases the volume to 48,000 mm³, a 20% increase. Both previews leave the project at 10 mm. To save the change, open the native project in the desktop editor, preview the desired dimensions there, then apply and save. Use numerical tolerances for geometric comparisons.

On Linux, use the path to the executable directly, for example `./build/zerix-cli self-test`. The built-in test uses temporary files and checks creation, review, native save and reload, undo, STEP round-trip and exports.

## Part options

All lengths use millimetres. Plate corners are rounded in plan view. The optional through holes are centred along X at the midline of the plate.

| Flag | Default | Meaning |
| --- | --- | --- |
| `--profile` | `plate` | Choose `plate` or `cylinder` |
| `--length` | 80 | Plate length or outer diameter of a cylinder |
| `--width` | 50 | Plate width. Omit for cylinders |
| `--thickness` | 10 | Pad height along Z |
| `--fillet` | 0 | Radius at the four vertical plate edges |
| `--holes` | 0 | Hole count from 0 to 64. A cylinder supports at most one central bore |
| `--diameter` | 8 | Diameter of each hole |
| `--pitch` | 20 | Centre-to-centre distance along X |

Dimensions must be finite and between 0.1 and 10,000 mm. The fillet is either zero or at least 0.01 mm and strictly below half of the shorter plate side. Holes must clear the outer walls and each other.

```powershell
& $zx create bracket.zirex --fillet 5 --holes 3 --diameter 8 --pitch 22
& $zx convert bracket.zirex profile.dxf
& $zx convert bracket.zirex profile.svg
& $zx convert bracket.zirex bracket.glb
& $zx create bushing.step --profile cylinder --length 40 --thickness 16 --holes 1 --diameter 12
```

| Command | Accepted files |
| --- | --- |
| `create OUTPUT [options]` | Creates .zirex, .step, .stp, .stl, .glb, .3mf, .scad, .dxf or .svg |
| `inspect INPUT` | Reads .zirex, .step or .stp |
| `convert INPUT OUTPUT` | Native projects support every output above. STEP inputs support STEP, STL, 3MF and GLB |
| `preview PROJECT TEXT` | Native project. Uses a fixed English or Persian thickness grammar |
| `propose PROJECT` | Native project. Reads a single versioned JSON request from standard input |

Both section commands also accept .zirex, .step and .stp as one component (ID 1). Standalone parts retain their original corner-based XY coordinates. For world normals X, Y and Z the in-plane axes are YZ, ZX and XY respectively. Areas and perimeters add per component even for overlapping parts. Section moments use centroidal axes in mm⁴. Use `minAxisDeg` for the angle from U toward V of the minimum moment axis, modulo 180°. A null angle indicates no unique direction.

The single-part SQLite file preserves editable parameters and history. Imported STEP solids are measurable without reconstructing the design history. The STEP reader accepts closed solids up to 64 MiB subject to geometric and triangle limits. DXF and SVG carry the native 1:1 XY profile. STL uses millimetre coordinates, although STL itself has no unit metadata. GLB uses metres and Y-up. Blender studio rendering is a separate workflow.

## Submit a read-only proposal

Zenix can launch a single process per request. Pass the project path as a separate argument. Send UTF-8 JSON to standard input, close input and read the single JSON response on standard output. Exit code 0 indicates success with `ok: true`. A rejected operation returns 1 and an object containing `ok: false` and an `error` message. Check the process status as well as the response. Apply your own timeout and use trusted project files.

The [request schema](../schemas/command-v1.schema.json) covers the supported subset of `zenix.command/1`. Its example works with a new `plate.zirex`.

```powershell
'{"schema":"zenix.command/1","id":"cmd-07","doc":"plate","baseRevision":0,"op":"parameter.set","args":{"path":"Pad.1.length","value":12,"unit":"mm"}}' | & $zx propose plate.zirex
```

For integration, read the current revision first. This Python example assumes the executable and sample file are in the current folder.

```python
import json
import os
from pathlib import Path
import subprocess

cli = Path("zerix-cli.exe" if os.name == "nt" else "zerix-cli").resolve()
project = Path("plate.zirex").resolve()

def run(action, data=b""):
    result = subprocess.run([cli, action, project], input=data, capture_output=True, timeout=30)
    reply = json.loads(result.stdout)
    if result.returncode or not reply["ok"]:
        raise RuntimeError(reply.get("error", "Zerix error"))
    return reply

current = run("inspect")
request = {
    "schema": "zenix.command/1", "id": "cmd-07", "doc": project.stem,
    "baseRevision": current["revision"], "op": "parameter.set",
    "args": {"path": "Pad.1.length", "value": 12, "unit": "mm"}
}
review = run("propose", json.dumps(request).encode("utf-8"))
print(review["status"], review["volumeMm3"], review["percentChange"])
```

The proposal returns `needs_review` and `sourceChanged: false`. There is no remote approval or write endpoint. Document identity here consists of a caller-supplied path, its basename without the final extension, and the saved revision. Keep a separate file identity or digest in the host if different folders can hold same-named documents. A proposal process reads only the saved state. Unsaved desktop changes are invisible to it.

Additional runtime checks complement the schema. Input is limited to 4,096 bytes and duplicate fields are rejected. Use a nonblank request ID up to 128 UTF-16 code units. The path must be `Pad.1.length` for the thickness parameter. Supported units are `mm`, `cm`, `m` and `in`. The converted value must fit the millimetre range and pass geometry validation.

## Regression tests

```sh
python tests/cli.py ./build/zerix-cli
python tests/assembly_cli.py ./build/zerix-cli
python tests/joints.py ./build/zerix-cli
python tests/travel.py ./build/zerix-cli
python tests/mass.py ./build/zerix-cli
python tests/agent_fit.py ./build/zerix-agent ./build/zerix-cli
python tests/agent_delta.py ./build/zerix-agent ./build/zerix-cli
python tests/agent_caliper.py ./build/zerix-agent ./build/zerix-cli
python tests/agent_wall.py ./build/zerix-agent ./build/zerix-cli
python tests/agent_draft.py ./build/zerix-agent ./build/zerix-cli
```

The tests use Python's standard library. They check the command boundary, invalid fields, stale revisions, input preservation, English and Persian proposals, Unicode filenames, STEP round-trip, GLB and STL structure, assembly geometry, component placement, and protection of existing output files.
