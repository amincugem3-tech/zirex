"""Generate exact seek offsets for the portable splash decoder."""
import argparse
import json
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("out", type=Path)
folder = parser.parse_args().out
movie = folder / "zerix-intro.mjpg"
frames = json.loads(subprocess.check_output([
    "ffprobe", "-v", "error", "-f", "mjpeg", "-show_packets",
    "-show_entries", "packet=pos,size", "-of", "json", movie]))["packets"]
offsets = [0]
for item in frames:
    if int(item["pos"]) != offsets[-1]:
        raise ValueError("Noncontiguous JPEG stream")
    offsets.append(offsets[-1] + int(item["size"]))
if len(frames) != 150 or offsets[-1] != movie.stat().st_size:
    raise ValueError("Expected 150 complete frames")
data = dict(width=1280,height=720,fps=30,offsets=offsets)
(folder / "zerix-intro.json").write_text(json.dumps(data,indent=2)+"\n",encoding="ascii")
