# Editable OpenSCAD export

Open a `.zirex` project in the part editor and choose **Export → OpenSCAD model** to create a standalone parametric model. Zerix writes the source text itself. To view it or generate a mesh, install [OpenSCAD](https://openscad.org/). The following PowerShell commands assume that OpenSCAD is on your PATH and the output files are new.

```powershell
.\zerix-cli.exe create mount.scad --fillet 6 --holes 3 --diameter 9 --pitch 21
.\zerix-cli.exe convert examples\plate.zirex plate.scad
openscad -D "thickness=12" -o thicker.stl plate.scad
```

Open the file in the OpenSCAD Customizer and change the dimensions in millimetres. Press F6 to render. The plate or cylinder grows upwards from the XY plane. The minimum corner of its bounding box stays at the origin. Cylinder length is the outside diameter. Set the corner radius to zero and choose at most one hole when switching to a cylinder. Invalid edits such as overlapping holes trigger assertions.

The file contains the current parameters, sketch and extrusion. Changes made in OpenSCAD stay in that file. Imported STEP solids have no editable Zerix sketch and cannot be exported this way.

The default 256 segments per circle approximate curves. For example, a 40 mm diameter cylinder has about 0.0015 mm of radial deviation at the midpoint of each segment. Increase the segment count for finer meshes. Use STEP for exact curved surfaces.

Run the integration tests with Python and OpenSCAD 2021.01 or newer.

```sh
python tests/openscad.py ./build/zerix-cli
```

The tests render the generated source to binary STL, check watertightness and through-hole count, compare dimensions and volume with the native model, and verify an independent thickness change.
