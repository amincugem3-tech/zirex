"""Verify the example STEP using Python with the FreeCAD and Part modules available."""

from pathlib import Path

import FreeCAD
import Part

SOURCE = Path(__file__).resolve().parents[1] / "labs" / "fit-study" / "example" / "balanced.step"


def verify(path):
    model = Part.read(str(path))
    assert model.isValid() and len(model.Solids) == 9
    # The clearance input drives both the housing and the bronze washer.
    # Require two distinct solids, allowing a cylinder to be split across faces.
    bores = {}
    for index, solid in enumerate(model.Solids):
        assert solid.isValid() and solid.Volume > 0
        for face in solid.Faces:
            surface = face.Surface
            if isinstance(surface, Part.Cylinder) and abs(surface.Radius - 12.158) < 1e-7:
                bores[index] = 2 * surface.Radius
    assert len(bores) == 2, bores
    print("FreeCAD", ".".join(FreeCAD.Version()[:3]), "solids", len(model.Solids),
          "faces", len(model.Faces), "volume (mm³)", model.Volume, "bores (mm)", bores)


if __name__ == "__main__":
    verify(SOURCE)
