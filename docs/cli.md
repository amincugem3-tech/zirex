# Zirex CLI for desktop and Zenix integration

`zirex-cli` builds and measures parts locally. It uses the same parametric document and OCCT geometry as the desktop editor. No Blender installation, display, network or model key is needed for these commands.

## Try a complete part

In PowerShell, open the extracted Windows application directory. Each output must have a new filename in an existing writable directory. Run these examples in a fresh directory or change the output names if they already exist.

```powershell
$zx = (Resolve-Path .\zirex-cli.exe).Path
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

On Linux, use the path to the executable directly, for example `./build/zirex-cli self-test`. The built-in test uses temporary files and checks creation, review, native save and reload, undo, STEP round-trip and exports.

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

The native SQLite file preserves editable parameters and history. Imported STEP solids are measurable without reconstructing the design history. The STEP reader accepts closed solids up to 64 MiB subject to geometric and triangle limits. DXF and SVG carry the native 1:1 XY profile. STL uses millimetre coordinates, although STL itself has no unit metadata. GLB uses metres and Y-up. Blender studio rendering is a separate workflow.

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

cli = Path("zirex-cli.exe" if os.name == "nt" else "zirex-cli").resolve()
project = Path("plate.zirex").resolve()

def run(action, data=b""):
    result = subprocess.run([cli, action, project], input=data, capture_output=True, timeout=30)
    reply = json.loads(result.stdout)
    if result.returncode or not reply["ok"]:
        raise RuntimeError(reply.get("error", "Zirex error"))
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
python tests/cli.py ./build/zirex-cli
```

The tests use Python's standard library. They check the command boundary, invalid fields, stale revisions, input preservation, English and Persian proposals, Unicode filenames, STEP round-trip, GLB and STL structure, and protection of existing output files.
