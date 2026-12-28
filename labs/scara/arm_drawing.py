"""Generate a nominal A4 SCARA drawing from the two link plates in robot.zasm.

Example: python arm_drawing.py robot.zasm links.dxf --svg links.svg
Requires ezdxf 1.4.x. The optional SVG is rendered from the reloaded DXF.
"""
import argparse
from dataclasses import dataclass
import io
import json
import math
from pathlib import Path

import ezdxf
from ezdxf.enums import TextEntityAlignment
from ezdxf.math import BoundingBox2d, arc_angle_span_rad

@dataclass(frozen=True)
class Plate:
    number: int
    name: str
    length: float
    width: float
    thickness: float
    diameter: float
    pitch: float
    radius: float
    holes: int

    @property
    def area(self):
        return (self.length * self.width - (4 - math.pi) * self.radius ** 2
                - self.holes * math.pi * (self.diameter / 2) ** 2)


def read_plate(assembly, number, name):
    item = assembly["parts"][number - 1]
    s = item["shape"]
    if (item["name"] != name or s["kind"] != "Plate" or s["count"] != 2 or
            s.get("cuts") or s.get("points") or item.get("cuts") or item.get("bindings")):
        raise ValueError(f"Expected a simple SCARA plate for part {number}.")
    fields = [s[k] for k in ("length", "width", "height", "diameter", "pitch", "fillet")]
    if not all(type(v) in (float, int) and math.isfinite(v) and v > 0 for v in fields):
        raise ValueError("Invalid plate dimensions.")
    p = Plate(number, name, *fields, s["count"])
    if not (p.length <= 145 and p.width <= 44 and p.radius * 2 < min(p.length,p.width)
            and p.diameter < min(p.width,p.pitch) and 60 <= p.pitch <= 110
            and p.pitch + 2 * p.diameter <= p.length):
        raise ValueError("Dimensions outside the supported SCARA sheet layout.")
    return p


def draw(doc, plates):
    m = doc.modelspace()
    doc.header["$MEASUREMENT"] = 1
    doc.header["$LWDISPLAY"] = 1
    for layer, color, rgb, weight in [
            ("PROFILE",7,(22,52,71),50), ("CUT",7,(22,52,71),50),
            ("CENTER",4,(96,143,159),13), ("DIM",4,(5,115,119),18),
            ("FRAME",8,(117,145,160),18), ("TITLE",7,(22,52,71),25),
            ("LABEL",4,(13,113,116),25), ("ACCENT",30,(224,126,37),50)]:
        doc.layers.add(layer,color=color,lineweight=weight).rgb = rgb
    doc.styles.add("ZX",font="DejaVuSans.ttf")
    doc.styles.add("ZX-BOLD",font="DejaVuSans-Bold.ttf")
    style = doc.dimstyles.add("ZX-MM")
    style.dxf.update(dict(dimtxt=2.65,dimtxsty="ZX",dimlfac=1,dimdec=3,dimzin=8,
                          dimexe=1.5,dimexo=1,dimasz=2.3,dimgap=.95,dimtad=1,
                          dimtoh=1,dimcen=0,dimtmove=1,dimtofl=0,dimdsep=46))
    def line(x,y,u,v,layer="FRAME"):
        m.add_line((x,y),(u,v),dxfattribs={"layer":layer})
    def text(x,y,value,size=2.2,layer="TITLE",bold=False):
        m.add_text(value,height=size,dxfattribs={"layer":layer,
                       "style":"ZX-BOLD" if bold else "ZX"}).set_placement(
                       (x,y),align=TextEntityAlignment.MIDDLE_LEFT)
    def axis(x,y,size,vertical=False):
        start=-size
        while start<size:
            for length in (7,1.3):
                if start>=size:break
                end=min(start+length,size)
                if vertical:line(x,y+start,x,y+end,"CENTER")
                else:line(x+start,y,x+end,y,"CENTER")
                start=end+1.25

    for y in (8,23,104,187,202):line(8,y,289,y)
    for x in (8,289):line(x,8,x,202)
    line(209,8,209,202)
    line(46,187,46,202)
    text(14,194.5,"ZERIX",4.35,"LABEL",True)
    text(52,194.5,"SCARA   /   LINK PLATES",4.2,bold=True)
    text(215,194.5,"ZR-11   /   05 + 09",3,bold=True)
    text(14,15.5,"NOMINAL GEOMETRY    /    NO TOLERANCES SPECIFIED",2.25,"LABEL",True)
    text(215,15.5,"A4    /    1:1    /    mm    /    1 OF 1",2.4,bold=True)
    for plate, cy in zip(plates,(145,63)):
        cx=103
        a,b=plate.length/2,plate.width/2
        l,r,d,u=cx-a,cx+a,cy-b,cy+b
        radius=plate.radius
        # The bulge belongs to the segment START vertex. Each corner is an exact quarter arc.
        q=math.tan(math.pi/8)
        m.add_lwpolyline([(l+radius,d,0),(r-radius,d,q),(r,d+radius,0),(r,u-radius,q),
                          (r-radius,u,0),(l+radius,u,q),(l,u-radius,0),(l,d+radius,q)],
                         format="xyb",close=True,dxfattribs={"layer":"PROFILE"})
        left,right=cx-plate.pitch/2,cx+plate.pitch/2
        axis(cx,cy,a+4)
        for x in (left,right):
            m.add_circle((x,cy),plate.diameter/2,dxfattribs={"layer":"CUT"})
            axis(x,cy,b+2,True)
        dims={"dimstyle":"ZX-MM","dxfattribs":{"layer":"DIM"}}
        m.add_linear_dim((cx,cy-31),(l,cy-b+radius),(r,cy-b+radius),**dims).render()
        m.add_linear_dim((cx,cy+30),(left,u+1),(right,u+1),**dims).render()
        m.add_linear_dim((21,cy),(l+radius,d),(l+radius,u),angle=90,**dims).render()
        m.add_radius_dim((r-radius,u-radius),radius=radius,location=(182,cy+23),**dims).render()
        m.add_diameter_dim((left,cy),radius=plate.diameter/2,location=(left+21,cy+9),**dims).render()
        line(215,cy+34,230,cy+34,"ACCENT")
        text(215,cy+27,f"PART   {plate.number:02d}",2.45,"LABEL",True)
        text(215,cy+17,plate.name,4,bold=True)
        for row,(label,val) in enumerate((
            ("Thickness",f"{plate.thickness:g} mm"),("Through holes",f"{plate.holes} x Ø{plate.diameter:g}"),
            ("Corners",f"4 x R{radius:g}"),("Net area",f"{plate.area:,.2f} mm²"))):
            y=cy+4-10*row
            line(215,y+5,283,y+5)
            text(215,y,label,2.1,"LABEL")
            text(250,y,val,2.25,bold=True)
    doc.set_modelspace_vport(height=220,center=(148.5,105))


def verify(doc,plates):
    audit=doc.audit()
    if audit.errors or audit.fixes:
        raise ValueError(f"DXF audit detected {len(audit.errors)} errors and {len(audit.fixes)} fixes.")
    m=doc.modelspace()
    dims=m.query("DIMENSION")
    profiles=m.query('LWPOLYLINE[layer=="PROFILE"]')
    holes=m.query('CIRCLE[layer=="CUT"]')
    if len(profiles)!=2 or len(holes)!=4 or len(dims)!=10 or doc.units!=ezdxf.units.MM:
        raise ValueError("Incomplete drawing or wrong units.")
    for i,(p,poly) in enumerate(zip(plates,profiles)):
        # Independently integrate the DXF chord polygon and four circular segments.
        corners=poly.get_points("xy")
        area=sum(x*v-y*u for (x,y),(u,v) in zip(corners,corners[1:]+corners[:1]))/2
        arcs=[e for e in poly.virtual_entities() if e.dxftype()=="ARC"]
        if not poly.closed or len(arcs)!=4:
            raise ValueError("Invalid closed outline.")
        for arc in arcs:
            a=arc.dxf
            theta=arc_angle_span_rad(math.radians(a.start_angle),math.radians(a.end_angle))
            area+=a.radius**2*(theta-math.sin(theta))/2
        area-=sum(math.pi*holes[2*i+j].dxf.radius**2 for j in (0,1))
        if not math.isclose(area,p.area,abs_tol=1e-7):
            raise ValueError("Incorrect profile net area.")
        for j,expected in enumerate((p.length,p.pitch,p.width,p.radius,p.diameter)):
            dim=dims[i*5+j]
            if not math.isclose(dim.get_measurement(),expected,abs_tol=1e-7):
                raise ValueError("Dimension does not match model.")


def render(doc):
    from ezdxf.addons.drawing import Frontend, RenderContext, svg, layout, config
    backend=svg.SVGBackend()
    policy=config.Configuration(background_policy=config.BackgroundPolicy.WHITE)
    Frontend(RenderContext(doc),backend,config=policy).draw_layout(doc.modelspace())
    return backend.get_string(layout.Page(297,210),settings=layout.Settings(fit_page=False),
                              render_box=BoundingBox2d([(0,0),(297,210)]))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input",type=Path)
    parser.add_argument("output",type=Path)
    parser.add_argument("--svg",type=Path)
    args=parser.parse_args()
    outputs=[args.output]+([args.svg] if args.svg else [])
    if args.output.suffix.lower()!=".dxf" or (args.svg and args.svg.suffix.lower()!=".svg"):
        parser.error("Use a DXF output and optionally a matching SVG.")
    if any(p.exists() or p.is_symlink() for p in outputs):
        parser.error("Choose new output filenames.")
    source=json.loads(args.input.read_bytes())
    if source.get("schema")!="zirex.assembly/1" or len(source.get("parts",[]))!=16:
        parser.error("Expected the unlinked 16-component SCARA example.")
    plates=[read_plate(source,5,"Shoulder link"),read_plate(source,9,"Elbow link")]
    doc=ezdxf.new("R2010",units=ezdxf.units.MM)
    draw(doc,plates)
    buffer=io.StringIO()
    doc.write(buffer)
    buffer.seek(0)
    reloaded=ezdxf.read(buffer)
    verify(reloaded,plates)
    picture=render(reloaded) if args.svg else None
    with args.output.open("x",encoding="utf-8",newline="") as f:
        f.write(buffer.getvalue())
    if picture:
        with args.svg.open("x",encoding="utf-8",newline="") as f:
            f.write(picture)
    print(json.dumps({"units":"mm","netAreasMm2":[p.area for p in plates],
                      "dimensions":10,"auditErrors":0,"auditFixes":0}))


if __name__=="__main__":
    main()
