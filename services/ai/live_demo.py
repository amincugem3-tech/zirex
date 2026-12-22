"""Inspect a live Zerix assembly or propose a change to the Linear stage sample."""

import argparse
import base64
import getpass
import json
from pathlib import Path
import sys
import uuid

from zerix_ai import Zerix, ZerixError


READ = {"zerix_live_state", "zerix_live_image"}
REVIEW = READ | {"zerix_live_snapshot", "zerix_definition", "zerix_edit",
                 "zerix_pair", "zerix_scan", "zerix_live_propose"}


def demo(client, read_only=False):
    state = client.call("zerix_live_state")
    revision = state["revision"]
    image = client.call("zerix_live_image")
    if image.get("revision", revision) != revision:
        raise ZerixError("The live assembly changed. Inspect the new revision first.")
    png = base64.b64decode(image["data"], validate=True)
    if image["mimeType"] != "image/png" or not png.startswith(b"\x89PNG\r\n\x1a\n"):
        raise ZerixError("Expected a PNG from the live viewport.")
    result = {"ok": True, "title": state["title"], "parts": state["parts"],
              "selectedId": state["selectedId"], "access": state["access"],
              "viewportBytes": len(png), "proposed": False}
    if read_only or state["access"] == "read":
        return result
    if state.get("pendingProposal"):
        raise ZerixError("Review or dismiss the existing proposal first.")
    if state["title"] != "Linear stage" or state["parts"] != 15:
        raise ZerixError("Open File > Linear stage or use --read-only.")

    # Keep the original desktop revision throughout. If someone edits the
    # assembly while we measure the copy, the desktop rejects this proposal.
    prefix = "stage-" + uuid.uuid4().hex[:12]
    saved = client.call("zerix_live_snapshot", {"revision": revision, "output": prefix + ".zasm"})
    source = {"input": saved["output"], "expectedSha256": saved["sha256"]}
    parts = {part["id"]: part for part in client.call("zerix_definition", source)["parts"]}
    if (parts[5]["name"] != "Right stop" or parts[6]["mate"] != "Slider"
            or parts[8]["mate"] != "Hinge"):
        raise ZerixError("Unexpected component layout. Open an unmodified Linear stage sample.")
    edited = client.call("zerix_edit", {
        **source, "output": prefix + "-extended.zasm",
        "parts": [{"id": 6, "travel": 90}, {"id": 8, "travel": 95}],
    })
    candidate = {"input": edited["output"], "expectedSha256": edited["sha256"]}
    pair = client.call("zerix_pair", {**candidate, "a": 6, "b": 5})
    if pair["state"] != "Clearance" or abs(pair["gapMm"] - 10) > 1e-5:
        raise ZerixError("Carriage clearance differs from the expected 10 mm. No proposal sent.")
    scan = client.call("zerix_scan", candidate)
    if not scan["complete"] or scan["interferences"] != 0:
        raise ZerixError("Could not verify the proposed position. No proposal sent.")
    reply = client.call("zerix_live_propose", {**candidate, "revision": revision, "apply": False})
    if not reply.get("pendingProposal"):
        raise ZerixError("Review was not confirmed. Check the live session before retrying.")
    result.update(proposed=True, files=[saved["output"], edited["output"]],
                  gapMm=pair["gapMm"], pairs=scan["pairs"], interferences=scan["interferences"])
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path, help="Folder selected in Live session")
    parser.add_argument("--agent", type=Path)
    parser.add_argument("--live", help="Session ID. Omit for a hidden prompt.")
    parser.add_argument("--read-only", action="store_true", help="Inspect without creating files")
    args = parser.parse_args()
    try:
        session = args.live if args.live is not None else getpass.getpass("Zerix session ID: ")
        client = Zerix(args.workspace, agent=args.agent, live=session, read_only=args.read_only,
                       only=READ if args.read_only else REVIEW)
        print(json.dumps(demo(client, args.read_only), indent=2, allow_nan=False))
    except (OSError, EOFError, ValueError, ZerixError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
