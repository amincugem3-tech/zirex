"""Fetch verified Windows build inputs or prepare a mirror of DLL sources."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
from concurrent.futures import ThreadPoolExecutor

HERE = Path(__file__).resolve().parent
HOME = Path(os.environ["WIN_HOME"]).resolve()
LOCK = json.loads((HERE / "dependencies.lock.json").read_text(encoding="utf-8"))


def checksum(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def fetch(package, directory=HOME / "dl"):
    target = directory / package["url"].rsplit("/", 1)[1]
    if not target.is_file():
        temp = target.with_suffix(target.suffix + ".part")
        subprocess.run(["curl", "--proto", "=https", "--proto-redir", "=https", "-fsSL",
                        "--retry", "3", package["url"], "-o", str(temp)], check=True)
        if checksum(temp) != package["sha256"]:
            raise ValueError(f"Bad checksum on download: {target.name}")
        temp.replace(target)
    if checksum(target) != package["sha256"]:
        raise ValueError(f"Bad cached checksum: {target.name}")
    return target


def mirror_sources(directory):
    directory.mkdir(parents=True, exist_ok=True)
    sources = {p["source"]: p["source_sha256"] for p in LOCK.values() if "source" in p}
    checksums = []
    for url, digest in sorted(sources.items()):
        archive = fetch({"url": url, "sha256": digest}, directory)
        print("Verified", archive.name, flush=True)
        checksums.append(f"{digest}  {archive.name}\n")
    (directory / "SHA256SUMS.txt").write_text("".join(checksums), encoding="utf-8")


def build_inputs():
    (HOME / "dl").mkdir(parents=True, exist_ok=True)
    (HOME / "tc").mkdir(exist_ok=True)
    with ThreadPoolExecutor(max_workers=3) as pool:
        for path in pool.map(fetch, LOCK.values()):
            print("Extracting", path.name, flush=True)
            if path.suffix == ".deb":
                subprocess.run(["dpkg-deb", "-x", path, HOME / "tc"], check=True)
            else:
                subprocess.run(["tar", "-xf", path, "-C", HOME], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sources-only", action="store_true",
                        help="download verified DLL sources into WIN_HOME/sources")
    if parser.parse_args().sources_only:
        mirror_sources(HOME / "sources")
    else:
        build_inputs()
