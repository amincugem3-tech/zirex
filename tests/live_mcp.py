"""Drive the real assembly editor through the official MCP Python client.

Run python tests/live_mcp.py /path/to/Zerix /path/to/zerix-agent.
Use binaries from the same installation. No display, API key or model is needed.
"""
import argparse
import asyncio
import base64
from contextlib import asynccontextmanager
from datetime import timedelta
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import time
import unittest

from mcp import ClientSession, McpError, StdioServerParameters
from mcp.client.stdio import stdio_client


class LiveMCP(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix live ")
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name).resolve() / "میز خطی"
        self.folder.mkdir()

    @asynccontextmanager
    async def editor(self, mode):
        marker = self.folder / "live-test.id"
        stop = self.folder / "live-test.stop"
        self.assertFalse(marker.exists() or stop.exists())
        with tempfile.TemporaryFile() as log:
            process = subprocess.Popen(
                [str(EDITOR), "--test-live", str(self.folder), mode],
                env={**os.environ, "QT_QPA_PLATFORM": "offscreen"},
                stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
            try:
                deadline = time.monotonic() + 60
                while process.poll() is None and time.monotonic() < deadline:
                    if marker.is_file():
                        token = marker.read_text(encoding="ascii").strip()
                        if re.fullmatch("[0-9a-f]{32}", token):
                            break
                    await asyncio.sleep(.05)
                else:
                    log.seek(0)
                    self.fail(f"Desktop startup failed ({process.poll()}): "
                              + log.read()[-2048:].decode(errors="replace"))
                yield token
                self.assertIsNone(process.poll(), "Desktop exited before shutdown")
            finally:
                if process.poll() is None:
                    stop.touch()
                    try:
                        await asyncio.to_thread(process.wait, timeout=15)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
                        raise
            self.assertEqual(process.returncode, 0)

    @asynccontextmanager
    async def connect(self, token=None, *, read_only=False, folder=None):
        args = ["--workspace", str(folder or self.folder)]
        if token:
            args.extend(["--live", token])
        if read_only:
            args.append("--read-only")
        server = StdioServerParameters(command=str(AGENT), args=args)
        async with stdio_client(server) as (reader, writer):
            async with ClientSession(reader, writer, read_timeout_seconds=timedelta(seconds=60)) as client:
                hello = await client.initialize()
                tools = (await client.list_tools()).tools
                names = {t.name for t in tools}
                self.assertEqual(len(tools), len(names))
                reads = {"zerix_live_state", "zerix_live_image", "zerix_live_draft", "zerix_live_wall",
                         "zerix_live_faces", "zerix_live_caliper", "zerix_live_delta",
                         "zerix_live_fits", "zerix_live_fit", "zerix_live_fit_window",
                         "zerix_live_fit_study"}
                writes = {"zerix_live_" + s for s in ("snapshot", "view", "propose", "history")}
                live = {n for n in names if n.startswith("zerix_live_")}
                expected = (reads if read_only else reads | writes) if token else set()
                self.assertEqual(live, expected)
                self.assertEqual(len(names - live), 36 if read_only else 75)
                for tool in tools:
                    if tool.name.startswith("zerix_live_"):
                        self.assertEqual(tool.annotations.readOnlyHint, tool.name in reads)
                if token:
                    self.assertFalse(token in str(hello) or token in str(tools),
                                     "Session ID leaked into model-visible metadata")
                yield client

    async def call(self, client, tool, *, error=False, **arguments):
        result = await client.call_tool("zerix_" + tool, arguments)
        self.assertEqual(result.isError, error, (tool, result.content[0].text[:300]))
        data = json.loads(result.content[0].text)
        self.assertEqual(data, result.structuredContent)
        self.assertIs(data["ok"], not error)
        if error:
            self.assertTrue(data["error"])
        return data

    async def image(self, client, *, bookmarks=None):
        args = {} if bookmarks is None else {"bookmarks": bookmarks}
        result = await client.call_tool("zerix_live_image", args)
        self.assertFalse(result.isError, result.structuredContent)
        self.assertNotIn("data", result.structuredContent)
        self.assertIs(result.structuredContent.get("cameraSheet", False), bookmarks is True)
        self.assertEqual([item.type for item in result.content], ["text", "image"])
        image = result.content[1]
        self.assertEqual(image.mimeType, "image/png")
        png = base64.b64decode(image.data, validate=True)
        self.assertTrue(png.startswith(b"\x89PNG\r\n\x1a\n"))
        size = struct.unpack(">II", png[16:24])
        self.assertGreater(min(size), 32)
        self.assertEqual(size, (result.structuredContent["width"], result.structuredContent["height"]))
        self.assertEqual(png[-8:-4], b"IEND")
        return png

    async def snapshot(self, client, revision, name, travel):
        saved = await self.call(client, "live_snapshot", revision=revision, output=name)
        self.assertNotIn("assembly", saved, "A snapshot should return file metadata, not raw CAD")
        content = (self.folder / name).read_bytes()
        self.assertEqual(saved["sha256"], hashlib.sha256(content).hexdigest())
        assembly = json.loads(content)
        self.assertEqual(len(assembly["parts"]), 15)
        self.assertAlmostEqual(assembly["parts"][5]["travel"], travel)
        return saved["sha256"]

    async def test_offline_pattern(self):
        async with self.connect() as client:
            with self.assertRaises(McpError):
                await client.call_tool("zerix_live_state", {})
            await self.call(client, "sample", name="stage", output="stage.zasm")
            source = (self.folder / "stage.zasm").read_bytes()
            grid = await self.call(client, "pattern", input="stage.zasm", id=4, mode="grid",
                                   output="rows.zasm", columns=2, rows=2, dx=40, dy=100)
            self.assertEqual(grid["newRootIds"], [16, 19, 22])
            self.assertEqual(grid["parts"], 24)
            parts = (await self.call(client, "inspect", input="rows.zasm"))["parts"]
            for root in grid["newRootIds"]:
                self.assertEqual([p["parentId"] for p in parts[root:root+2]], [root, root])
            ring = await self.call(client, "pattern", input="stage.zasm", id=4, mode="circular",
                                   output="ring.zasm", children=False, columns=4)
            self.assertEqual(ring["added"], 3)
            parts = (await self.call(client, "inspect", input="ring.zasm"))["parts"]
            self.assertAlmostEqual(parts[15]["originMm"][0], 0)
            self.assertAlmostEqual(parts[15]["originMm"][1], -81)
            await self.call(client, "pattern", input="stage.zasm", id=1, mode="grid",
                            output="overflow.zasm", columns=7, error=True)
            self.assertFalse((self.folder / "overflow.zasm").exists())
            self.assertEqual((self.folder / "stage.zasm").read_bytes(), source)

    async def test_access_and_lifetime(self):
        async with self.editor("read") as token:
            async with self.connect(token, read_only=True) as client:
                state = await self.call(client, "live_state")
                self.assertEqual((state["access"], state["selectedId"], state["parts"]), ("read", 6, 15))
                await self.image(client)
                rev = state["revision"]
                with self.assertRaises(McpError):
                    await client.call_tool("zerix_live_view", {"revision": rev, "id": 8})
            # Dropping the CLI read-only flag cannot upgrade the desktop's permissions.
            async with self.connect(token) as client:
                await self.call(client, "live_view", revision=rev, id=8, error=True)
                await self.call(client, "live_view", revision=rev,
                                bookmark={"action": "save", "slot": 1}, error=True)
                await self.call(client, "live_snapshot", revision=rev, output="blocked.zasm", error=True)
                self.assertFalse((self.folder / "blocked.zasm").exists())
                unchanged = await self.call(client, "live_state")
                self.assertEqual(unchanged["selectedId"], 6)
                self.assertEqual(unchanged["bookmarks"], [])
            async with self.connect(token, folder=self.folder.parent) as client:
                await self.call(client, "live_state", error=True)
            wrong = ("1" if token[0] == "0" else "0") + token[1:]
            async with self.connect(wrong) as client:
                await self.call(client, "live_state", error=True)
        async with self.connect(token) as client:
            await self.call(client, "live_state", error=True)

    async def test_fit(self):
        async with self.editor("read") as token, self.connect(token, read_only=True) as client:
            start = await self.call(client, "live_state")
            revision = start["revision"]
            before = await self.image(client)
            scan = await self.call(client, "live_fits", revision=revision)
            self.assertEqual(scan["pairCount"], 4)
            self.assertEqual(scan["revision"], revision)
            select = dict(revision=revision, holeId=7, shaftId=9)
            pair, = (await self.call(client, "live_fits", **select))["pairs"]
            req = dict(**select, holeFace=pair["holeFace"], shaftFace=pair["shaftFace"])
            self.assertAlmostEqual(pair["radialMm"], .1)
            raw = await self.call(client, "live_fit", **req)
            self.assertTrue(raw["meetsRequirement"])
            self.assertAlmostEqual(raw["minRadialMm"], .1)
            settings = dict(holeLowUm=-20, shaftHighUm=10, requiredRadialMm=.08,
                            shaftPpmK=20, shaftDeltaC=100)
            result = await client.call_tool("zerix_live_fit", dict(**req, settings=settings, image=True))
            self.assertFalse(result.isError, result.structuredContent)
            data = result.structuredContent
            self.assertAlmostEqual(data["minRadialMm"], (8.18 - 8.01 * 1.002) / 2)
            self.assertFalse(data["meetsRequirement"])
            self.assertTrue(data["sweep"][0]["meetsRequirement"])
            self.assertEqual(data["revision"], revision)
            self.assertEqual([i.type for i in result.content], ["text", "image"])
            png = base64.b64decode(result.content[1].data, validate=True)
            self.assertEqual(struct.unpack(">II", png[16:24]), (1800, 1120))
            for bad in (dict(revision="old"), dict(shaftId=7), dict(holeFace=1),
                        dict(settings={"holeLowUm": 10}), dict(settings={"units": "mm"}), dict(image="yes")):
                await self.call(client, "live_fit", error=True, **{**req, **bad})
            await self.call(client, "live_fits", error=True, revision="old")
            end = await self.call(client, "live_state")
            for key in ("revision", "cameraPose", "bookmarks", "selectedId"):
                self.assertEqual(start[key], end[key])
            self.assertEqual(before, await self.image(client))

    async def test_fit_study(self):
        # The default linear stage has no editable input. Load the linked
        # assembly once, then drive the study from an independent read-only client.
        example = Path(__file__).resolve().parents[1] / "examples/fit-study.json"
        request = json.loads(example.read_bytes())
        async with self.editor("edit") as token, self.connect(token) as writer:
            old = await self.call(writer, "live_state")
            sample = await self.call(writer, "sample", name="parameters", output="housing.zasm")
            loaded = await self.call(writer, "live_propose", revision=old["revision"],
                                     input=sample["output"], expectedSha256=sample["sha256"], apply=True)
            async with self.connect(token, read_only=True) as client:
                start = await self.call(client, "live_state")
                self.assertEqual(start["revision"], loaded["revision"])
                before = await self.image(client)
                req = dict(request, revision=start["revision"], values=[.157, .158, .160])
                result = await client.call_tool("zerix_live_fit_study", dict(req, image=True))
                self.assertFalse(result.isError, result.structuredContent)
                study = result.structuredContent
                self.assertEqual(study["revision"], start["revision"])
                self.assertEqual((study["nearestIndex"], study["balancedIndex"]), (1, 2))
                self.assertEqual([r["eligible"] for r in study["rows"]], [True, True, False])
                self.assertAlmostEqual(study["rows"][1]["worstMarginMm"], .00140272)
                self.assertNotIn("data", study)
                self.assertEqual([i.type for i in result.content], ["text", "image"])
                png = base64.b64decode(result.content[1].data, validate=True)
                self.assertEqual(struct.unpack(">II", png[16:24]), (1800, 1120))
                plain = await self.call(client, "live_fit_study", **dict(req, values=[.155]))
                self.assertIsNone(plain["balancedIndex"])
                self.assertIsNone(plain["nearestIndex"])
                for bad in (dict(revision=old["revision"]), dict(parameter="bore_d"),
                            dict(values=[]), dict(values=[.15, .15]), dict(settings={}),
                            dict(holeId=1), dict(image="yes")):
                    await self.call(client, "live_fit_study", error=True, **{**req, **bad})
                end = await self.call(client, "live_state")
                for key in ("revision", "parameters", "massG", "cameraPose", "bookmarks", "selectedId"):
                    self.assertEqual(start[key], end[key])
                self.assertEqual(before, await self.image(client))

    async def test_fit_window(self):
        async with self.editor("read") as token, self.connect(token, read_only=True) as client:
            start = await self.call(client, "live_state")
            select = dict(revision=start["revision"], holeId=7, shaftId=9)
            before = await self.image(client)
            pair, = (await self.call(client, "live_fits", **select))["pairs"]
            settings = dict(holeLowUm=-20, shaftHighUm=10, requiredRadialMm=.08,
                            maximumRadialMm=.11, shaftPpmK=20, shaftDeltaC=100, boreStepUm=2)
            req = dict(**select, holeFace=pair["holeFace"], shaftFace=pair["shaftFace"], settings=settings)
            data = await self.call(client, "live_fit_window", **req)
            self.assertEqual(data["revision"], start["revision"])
            self.assertFalse(data["meetsWindow"])
            self.assertAlmostEqual(data["minRadialMm"], (8.18 - 8.01*1.002)/2)
            self.assertAlmostEqual(data["maxRadialMm"], .1)
            self.assertEqual(data["recommendedChangeUm"], 8)
            result = await client.call_tool("zerix_live_fit_window", dict(**req, image=True))
            self.assertFalse(result.isError, result.structuredContent)
            self.assertEqual(result.structuredContent["corners"], data["corners"])
            self.assertEqual([i.type for i in result.content], ["text", "image"])
            self.assertNotIn("data", result.structuredContent)
            png = base64.b64decode(result.content[1].data, validate=True)
            self.assertTrue(png.startswith(b"\x89PNG\r\n\x1a\n"))
            self.assertEqual(struct.unpack(">II", png[16:24]),
                             (result.structuredContent["width"], result.structuredContent["height"]))
            for bad in (dict(revision="old"), dict(shaftId=7), dict(settings={}),
                        dict(settings=dict(settings, maximumRadialMm=.07)), dict(image="yes")):
                await self.call(client, "live_fit_window", error=True, **{**req, **bad})
            end = await self.call(client, "live_state")
            for key in ("revision", "cameraPose", "bookmarks", "selectedId"):
                self.assertEqual(start[key], end[key])
            self.assertEqual(before, await self.image(client))

    async def test_delta(self):
        # The identical rails occupy different positions in the linear stage.
        async with self.editor("read") as token, self.connect(token, read_only=True) as client:
            start = await self.call(client, "live_state")
            req = dict(revision=start["revision"], beforeId=2, afterId=3, toleranceMm=0.1)
            before = await self.image(client)
            result = await client.call_tool("zerix_live_delta", dict(**req, image=True))
            self.assertFalse(result.isError, result.structuredContent)
            self.assertEqual([i.type for i in result.content], ["text", "image"])
            png = base64.b64decode(result.content[1].data, validate=True)
            self.assertEqual(struct.unpack(">II", png[16:24]), (1800, 1120))
            world = result.structuredContent
            self.assertEqual(world["frame"], "world")
            self.assertEqual(world["relation"], "separate")
            self.assertEqual(world["revision"], start["revision"])
            self.assertAlmostEqual(world["netMm3"], 0)
            self.assertAlmostEqual(world["changedMm3"], 2 * world["beforeMm3"])
            local = await self.call(client, "live_delta", **req, frame="local")
            self.assertEqual(local["frame"], "local")
            self.assertEqual(local["relation"], "equal")
            self.assertEqual(local["changedMm3"], 0)
            self.assertEqual(local["changes"]["outsideCount"], 0)
            for bad in (dict(revision="old"), dict(beforeId=16), dict(toleranceMm=-1),
                        dict(frame="auto"), dict(image="yes")):
                await self.call(client, "live_delta", error=True, **{**req, **bad})
            end = await self.call(client, "live_state")
            for key in ("revision", "cameraPose", "bookmarks", "selectedId"):
                self.assertEqual(start[key], end[key])
            self.assertEqual(before, await self.image(client))

    async def test_caliper(self):
        async with self.editor("read") as token, self.connect(token, read_only=True) as client:
            start = await self.call(client, "live_state")
            revision = start["revision"]
            before = await self.image(client)
            page = await self.call(client, "live_faces", revision=revision, id=1, count=2)
            self.assertEqual(page["next"], 3)
            self.assertEqual([x["face"] for x in page["faces"]], [1, 2])
            self.assertGreater(page["faces"][0]["areaMm2"], 0)
            last = await self.call(client, "live_faces", revision=revision, id=1, first=page["faceCount"])
            self.assertIsNone(last["next"])
            pair = dict(revision=revision, idA=1, faceA=1, idB=2, faceB=1)
            gap = await self.call(client, "live_caliper", **pair)
            self.assertGreaterEqual(gap["distanceMm"], 0)
            self.assertNotIn("withinTolerance", gap)
            self.assertEqual(gap["faceA"], page["faces"][0])
            self.assertEqual(gap["revision"], revision)
            result = await client.call_tool("zerix_live_caliper", dict(
                **pair, nominalMm=gap["distanceMm"], toleranceMm=.01, image=True))
            self.assertFalse(result.isError, result.structuredContent)
            self.assertTrue(result.structuredContent["withinTolerance"])
            self.assertEqual([i.type for i in result.content], ["text", "image"])
            png = base64.b64decode(result.content[1].data, validate=True)
            self.assertEqual(struct.unpack(">II", png[16:24]), (1800, 1120))
            for bad in (dict(revision="old"), dict(idB=1), dict(faceA=page["faceCount"]+1),
                        dict(nominalMm=3), dict(toleranceMm=.2), dict(image="yes")):
                await self.call(client, "live_caliper", error=True, **{**pair, **bad})
            await self.call(client, "live_faces", error=True, revision="old", id=1)
            await self.call(client, "live_faces", error=True, revision=revision, id=1, count=65)
            end = await self.call(client, "live_state")
            for key in ("revision", "cameraPose", "bookmarks", "selectedId"):
                self.assertEqual(start[key], end[key])
            self.assertEqual(before, await self.image(client))

    async def test_wall(self):
        async with self.editor("read") as token, self.connect(token, read_only=True) as client:
            start = await self.call(client, "live_state")
            req = dict(id=1, revision=start["revision"], lowerMm=3, upperMm=7)
            before = await self.image(client)
            a = await self.call(client, "live_wall", **req)
            self.assertEqual(a["revision"], start["revision"])
            self.assertEqual(a["mode"], "mesh")
            surface = await self.call(client, "live_wall", mode="surface", **req)
            self.assertEqual(surface["mode"], "surface")
            self.assertGreater(surface["measured"], 0)
            self.assertNotIn("faces", a)
            self.assertGreater(a["measured"], 0)
            self.assertAlmostEqual(a["areaMm2"], sum(a[k+"Mm2"] for k in ("thin","inRange","thick","unresolved")))
            face = a["thinnest"]["face"]
            result = await client.call_tool("zerix_live_wall", {**req, "image": True, "face": face})
            self.assertFalse(result.isError, result.structuredContent)
            details = result.structuredContent
            self.assertEqual(details["surface"]["face"], face)
            self.assertEqual(details["surface"]["thinnest"], a["thinnest"])
            self.assertNotIn("data", details)
            self.assertEqual([i.type for i in result.content], ["text", "image"])
            png = base64.b64decode(result.content[1].data, validate=True)
            self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
            self.assertEqual(struct.unpack(">II", png[16:24]), (details["width"], details["height"]))
            for bad in (dict(revision="old"), dict(id=96), dict(face=a["faceCount"]+1),
                        dict(lowerMm=0), dict(upperMm=3), dict(upperMm=-1)):
                await self.call(client, "live_wall", error=True, **{**req, **bad})
            end = await self.call(client, "live_state")
            for key in ("revision", "cameraPose", "bookmarks", "selectedId"):
                self.assertEqual(start[key], end[key])
            self.assertEqual(before, await self.image(client))
            self.assertFalse(list(self.folder.glob("*.png")))

    async def test_draft(self):
        async with self.editor("read") as token, self.connect(token, read_only=True) as client:
            start = await self.call(client, "live_state")
            req = dict(id=1, revision=start["revision"], direction=[0, 0, 5], minDeg=3)
            before = await self.image(client)
            a = await self.call(client, "live_draft", **req)
            self.assertEqual(a["revision"], start["revision"])
            self.assertEqual(a["direction"], [0, 0, 1])
            self.assertNotIn("faces", a)
            face = await self.call(client, "live_draft", face=1, **req)
            self.assertEqual(face["surface"]["face"], 1)
            self.assertGreater(face["surface"]["areaMm2"], 0)
            await self.call(client, "live_draft", error=True, face=a["faceCount"]+1, **req)
            self.assertGreater(a["areaMm2"], 0)
            self.assertAlmostEqual(a["areaMm2"], sum(a[k+"Mm2"] for k in ("positive", "negative", "blocked", "shallow")))
            result = await client.call_tool("zerix_live_draft", {**req, "image": True, "direction": [0, 0, -1]})
            self.assertFalse(result.isError, result.structuredContent)
            details = result.structuredContent
            self.assertAlmostEqual(details["positiveMm2"], a["negativeMm2"])
            self.assertAlmostEqual(details["reviewPercent"], a["reviewPercent"])
            self.assertNotIn("data", details)
            self.assertEqual([i.type for i in result.content], ["text", "image"])
            png = base64.b64decode(result.content[1].data, validate=True)
            self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
            self.assertEqual(struct.unpack(">II", png[16:24]), (details["width"], details["height"]))
            for bad in (dict(revision="old"), dict(id=96), dict(direction=[0, 0, 0]), dict(minDeg=46), dict(direction=[0])):
                await self.call(client, "live_draft", error=True, **{**req, **bad})
            end = await self.call(client, "live_state")
            for key in ("revision", "cameraPose", "bookmarks", "selectedId"):
                self.assertEqual(start[key], end[key])
            self.assertEqual(before, await self.image(client))
            self.assertFalse(list(self.folder.glob("*.png")))

    async def test_bookmarks(self):
        async with self.editor("review") as token, self.connect(token) as client:
            initial = await self.call(client, "live_state")
            rev = initial["revision"]
            self.assertEqual(initial["bookmarks"], [])
            await self.call(client, "live_image", bookmarks=True, error=True)
            await self.call(client, "live_image", bookmarks="true", error=True)
            top = await self.call(client, "live_view", revision=rev, camera="Top")
            self.assertAlmostEqual(top["cameraPose"]["elevation"], 90)
            self.assertGreater(top["cameraPose"]["zoom"], 0)
            self.assertIsInstance(top["cameraPose"]["perspective"], bool)
            reference = hashlib.sha256(await self.image(client)).digest()
            label = "نمای بالا"
            save = {"action": "save", "slot": 9, "label": "  " + label + "  "}
            saved = await self.call(client, "live_view", revision=rev, bookmark=save)
            self.assertEqual(saved["bookmarks"], [{"slot": 9, "label": label}])
            async with self.connect(token, read_only=True) as reader:
                status = await self.call(reader, "live_state")
                self.assertEqual(status["bookmarks"], saved["bookmarks"])
                self.assertEqual(status["cameraPose"], top["cameraPose"])
                single = await self.image(reader, bookmarks=True)
                self.assertNotEqual(hashlib.sha256(single).digest(), reference)

            other = await self.call(client, "live_view", revision=rev, camera="Front")
            self.assertNotEqual(other["cameraPose"], top["cameraPose"])
            front = await self.image(client, bookmarks=False)
            self.assertNotEqual(hashlib.sha256(front).digest(), reference)
            both = await self.call(client, "live_view", revision=rev,
                                   bookmark={"action": "save", "slot": 2, "label": "Front"})
            async with self.connect(token, read_only=True) as reader:
                sheet = await self.image(reader, bookmarks=True)
                self.assertNotEqual(sheet, single)
                self.assertNotEqual(sheet, front)
                self.assertEqual(await self.image(reader), front)
                status = await self.call(reader, "live_state")
                for key in ("bookmarks", "cameraPose", "revision", "selectedId", "canUndo",
                            "canRedo", "unsaved", "wire", "isolate", "dimensions", "explode"):
                    self.assertEqual(status[key], both[key])
            await self.call(client, "live_view", revision=rev,
                            bookmark={"action": "delete", "slot": 2})
            recall = {"action": "recall", "slot": 9}
            for bad in (save, dict(save, slot=1), dict(save, slot=0), dict(save, slot=10),
                        dict(save, slot=1.5), dict(save, slot=1, label="A"*41),
                        dict(save, slot=1, label="a\nb"), dict(save, slot=1, label="  "),
                        dict(recall, slot=1), dict(recall, action="move"),
                        dict(recall, label="New"), dict(recall, extra=True)):
                await self.call(client, "live_view", revision=rev, bookmark=bad, error=True)
            await self.call(client, "live_view", revision=rev, bookmark=recall, id=8, error=True)
            await self.call(client, "live_view", revision="stale", bookmark=recall, error=True)
            unchanged = await self.call(client, "live_state")
            for key in ("bookmarks", "cameraPose", "revision", "selectedId"):
                self.assertEqual(unchanged[key], other[key])

            # The next image must already show the recalled pose, with no delay.
            restored = await self.call(client, "live_view", revision=rev, bookmark=recall)
            self.assertEqual(restored["cameraPose"], top["cameraPose"])
            self.assertFalse(restored["cameraMoving"])
            self.assertTrue(restored["ready"])
            self.assertEqual(hashlib.sha256(await self.image(client)).digest(), reference)
            await self.call(client, "live_view", revision=rev, camera="Right", id=8, wire=True)
            again = await self.call(client, "live_view", revision=rev, bookmark=recall)
            self.assertEqual(again["selectedId"], 8)
            self.assertTrue(again["wire"])
            self.assertEqual(again["cameraPose"], top["cameraPose"])
            after = await self.call(client, "live_view", revision=rev,
                                    bookmark={"action": "delete", "slot": 9})
            self.assertEqual(after["bookmarks"], [])
            for key in ("revision", "canUndo", "canRedo", "unsaved"):
                self.assertEqual(after[key], initial[key])
            await self.call(client, "live_view", revision=rev, bookmark=recall, error=True)

    async def test_review_and_viewport(self):
        async with self.editor("review") as token, self.connect(token) as client:
            before = await self.image(client)
            state = await self.call(client, "live_state")
            self.assertEqual(state["access"], "review")
            view = await self.call(client, "live_view", revision=state["revision"],
                                   id=8, camera="Top", isolate=True, dimensions=True, fit=True)
            self.assertEqual(view["selectedId"], 8)
            self.assertNotEqual(before, await self.image(client))
            rev = view["revision"]
            await self.call(client, "live_view", revision=rev, id=16, error=True)
            self.assertEqual((await self.call(client, "live_state"))["selectedId"], 8)
            await self.snapshot(client, rev, "میز.zasm", 28)
            await self.call(client, "joint", input="میز.zasm", id=6, value=90, output="review.zasm")
            await self.call(client, "live_propose", revision=rev, input="review.zasm",
                            apply=True, error=True)
            self.assertFalse((await self.call(client, "live_state"))["pendingProposal"])
            pending = await self.call(client, "live_propose", revision=rev, input="review.zasm")
            self.assertTrue(pending["pendingProposal"])
            current = await self.call(client, "live_state")
            self.assertTrue(current["pendingProposal"])
            self.assertFalse(current["canUndo"])
            await self.snapshot(client, current["revision"], "unchanged.zasm", 28)

    async def test_motion_export(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            start = await self.call(client, "live_state")
            snap = await self.call(client, "live_snapshot", revision=start["revision"], output="stage.zasm")
            source = dict(input="stage.zasm", expectedSha256=snap["sha256"], mode="loop", seconds=4)
            glb = await self.call(client, "motion", **source, joint=6, output="حرکت.glb")
            self.assertEqual(glb["type"], "Slider")
            self.assertIn(6, glb["animatedIds"])
            content = (self.folder/"حرکت.glb").read_bytes()
            self.assertEqual(content[:4], b"glTF")
            self.assertEqual(hashlib.sha256(content).hexdigest(), glb["sha256"])
            await self.call(client, "motion", **source, joint=1, output="bad.glb", error=True)
            self.assertFalse((self.folder/"bad.glb").exists())
            self.assertEqual((await self.call(client, "live_state"))["revision"], start["revision"])

    async def test_sequence(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            start = await self.call(client, "live_state")
            rev = start["revision"]
            digest = await self.snapshot(client, rev, "میز.zasm", 28)
            model = dict(input="میز.zasm", expectedSha256=digest)
            clip = await self.call(client, "keyframes", **model, output="حرکت.zmotion")
            src = dict(model, clip="حرکت.zmotion", expectedClipSha256=clip["sha256"])
            async with self.connect(token, read_only=True) as reader:
                pose = await self.call(reader, "sequence", **src, time=1.5)
                parts = pose["pose"]["parts"]
                self.assertAlmostEqual(parts[5]["travel"], 82)
                self.assertAlmostEqual(parts[7]["travel"], 37.5)
                path = await self.call(reader, "trace", **src, id=6, samples=9, other=5)
                self.assertAlmostEqual(path["sampledLengthMm"], 144)
                self.assertAlmostEqual(path["minGapMm"], 18)
            for name in ("motion.glb", "pose.zasm"):
                data = await self.call(client, "sequence_export", **src, output=name,
                                       **({"time":1.5} if name.endswith(".zasm") else {}))
                self.assertEqual(data["sha256"], hashlib.sha256((self.folder/name).read_bytes()).hexdigest())
            report = await self.call(client, "trace_export", **src, id=6, samples=9, other=5, output="path.csv")
            self.assertEqual(report["rows"], path["rows"])
            self.assertEqual((await self.call(client, "live_state"))["revision"], rev)
            changed = await self.call(client, "live_propose", revision=rev, input="pose.zasm",
                                      expectedSha256=data["sha256"], apply=True)
            await self.snapshot(client, changed["revision"], "applied.zasm", 82)
            self.assertAlmostEqual(json.loads((self.folder/"applied.zasm").read_bytes())["parts"][7]["travel"], 37.5)
            undone = await self.call(client, "live_history", revision=changed["revision"], action="undo")
            await self.snapshot(client, undone["revision"], "restored.zasm", 28)

    async def test_audit(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            start = await self.call(client, "live_state")
            sample = await self.call(client, "sample", name="shuttle", output="shuttle.zasm")
            loaded = await self.call(client, "live_propose", revision=start["revision"],
                                     input=sample["output"], expectedSha256=sample["sha256"], apply=True)
            rev = loaded["revision"]
            snap = await self.call(client, "live_snapshot", revision=rev, output="source.zasm")
            src = dict(input=snap["output"], expectedSha256=snap["sha256"])
            clip = await self.call(client, "keyframes", **src, output="cycle.zmotion")
            scan = dict(src, clip=clip["output"], expectedClipSha256=clip["sha256"])
            async with self.connect(token, read_only=True) as reader:
                audit = await self.call(reader, "audit", **scan, summaryOnly=True)
                self.assertTrue(audit["complete"] and audit["resolved"] and audit["rowsOmitted"])
                self.assertNotIn("rows", audit)
                self.assertEqual((audit["selected"], audit["violations"]), (9, 2))
                self.assertEqual((audit["firstA"], audit["firstB"]), (4, 5))
                self.assertTrue(audit["possibleFrom"] <= .302 <= audit["firstHit"])
            cross = await self.call(client, "audit_export", **scan, scope="cross",
                                    groupA=[2, 4], groupB=[3, 5], output="برخورد.json")
            self.assertEqual((cross["selected"], cross["violations"]), (4, 2))
            self.assertEqual(cross["firstHit"], audit["firstHit"])
            saved = (self.folder/cross["output"]).read_bytes()
            self.assertEqual(cross["sha256"], hashlib.sha256(saved).hexdigest())
            self.assertEqual(cross["rows"], json.loads(saved)["rows"])
            pose = await self.call(client, "sequence_export", **scan, time=audit["firstHit"],
                                   output="first.zasm")
            self.assertEqual((await self.call(client, "live_state"))["revision"], rev)
            changed = await self.call(client, "live_propose", revision=rev, input=pose["output"],
                                      expectedSha256=pose["sha256"], apply=True)
            now = await self.call(client, "live_snapshot", revision=changed["revision"], output="applied.zasm")
            pair = dict(a=audit["firstA"], b=audit["firstB"])
            hit = await self.call(client, "pair", input=now["output"], expectedSha256=now["sha256"], **pair)
            self.assertIn(hit["state"], ("Contact", "Interference"))
            undone = await self.call(client, "live_history", revision=changed["revision"], action="undo")
            old = await self.call(client, "live_snapshot", revision=undone["revision"], output="undo.zasm")
            clear = await self.call(client, "pair", input=old["output"], expectedSha256=old["sha256"], **pair)
            self.assertEqual(clear["state"], "Clearance")

    async def test_sweep(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            start = await self.call(client, "live_state")
            fixture = await self.call(client, "sample", name="fixture", output="fixture.zasm")
            loaded = await self.call(client, "live_propose", revision=start["revision"],
                                     input="fixture.zasm", expectedSha256=fixture["sha256"], apply=True)
            rev = loaded["revision"]
            snap = await self.call(client, "live_snapshot", revision=rev, output="source.zasm")
            source = dict(input="source.zasm", expectedSha256=snap["sha256"])
            clip = await self.call(client, "keyframes", **source, output="cycle.zmotion")
            scan = dict(clip="cycle.zmotion", expectedClipSha256=clip["sha256"], samples=41, clearanceMm=4)
            async with self.connect(token, read_only=True) as reader:
                guard = dict(a=15, b=20, clearanceMm=0, clip=scan["clip"], expectedClipSha256=clip["sha256"])
                hit = await self.call(reader, "guard", **source, **guard)
                self.assertEqual(hit["status"], "Violation")
                self.assertTrue(hit["resolved"])
                self.assertLessEqual(hit["bracketMs"], 1.)
                self.assertLess(hit["firstHit"], 1.)
                before = await self.call(reader, "sweep", **source, **scan)
                self.assertEqual((before["pairs"], before["interferences"], before["errors"]), (190, 16, 0))
            lower = await self.call(client, "configure", **source, output="lower.zasm",
                                    parameters=[dict(name="divider", value=42)])
            after = await self.call(client, "sweep_export", input="lower.zasm", expectedSha256=lower["sha256"],
                                    **scan, output="بازبینی.json")
            self.assertTrue(after["complete"])
            self.assertEqual(after["interferences"], 0)
            self.assertEqual(after["sha256"], hashlib.sha256((self.folder/"بازبینی.json").read_bytes()).hexdigest())
            self.assertEqual((await self.call(client, "live_state"))["revision"], rev)
            changed = await self.call(client, "live_propose", revision=rev, input="lower.zasm",
                                      expectedSha256=lower["sha256"], apply=True)
            await self.call(client, "live_snapshot", revision=changed["revision"], output="applied.zasm")
            closed = await self.call(client, "guard_export", input="applied.zasm", **guard, output="فاصله.json")
            self.assertEqual(closed["status"], "Clear")
            self.assertGreater(closed["lowerBoundMm"], 0)
            self.assertEqual(closed["sha256"], hashlib.sha256((self.folder/"فاصله.json").read_bytes()).hexdigest())
            result = await self.call(client, "sweep", input="applied.zasm", **scan)
            self.assertEqual(result["events"], after["events"])
            undo = await self.call(client, "live_history", revision=changed["revision"], action="undo")
            await self.call(client, "live_snapshot", revision=undo["revision"], output="undo.zasm")
            restored = await self.call(client, "sweep", input="undo.zasm", **scan)
            self.assertEqual(restored["events"], before["events"])

    async def test_sheet_metal(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            start = await self.call(client, "live_state")
            sample = await self.call(client, "sample", name="sheet", output="rail.zasm")
            loaded = await self.call(client, "live_propose", revision=start["revision"],
                                     input="rail.zasm", expectedSha256=sample["sha256"], apply=True)
            revision = loaded["revision"]
            snap = await self.call(client, "live_snapshot", revision=revision, output="source.zasm")
            source = {"input": "source.zasm", "expectedSha256": snap["sha256"]}
            async with self.connect(token, read_only=True) as reader:
                base = await self.call(reader, "unfold", id=1, **source)
                self.assertEqual(len(base["bends"]), 4)
                fit = await self.call(reader, "calibrate", id=1, blankLengthMm=185.5, **source)
                self.assertAlmostEqual(fit["flatLengthMm"], 185.5)
            revised = await self.call(client, "edit", **source, output="fit.zasm",
                                      parts=[{"id": 1, "shape": {"kFactor": fit["kFactor"]}}])
            applied = await self.call(client, "live_propose", revision=revision, input="fit.zasm",
                                      expectedSha256=revised["sha256"], apply=True)
            self.assertNotEqual(applied["revision"], revision)
            await self.call(client, "live_snapshot", revision=applied["revision"], output="current.zasm")
            flat = await self.call(client, "unfold_export", input="current.zasm", id=1, output="ورق.dxf")
            self.assertAlmostEqual(flat["flatLengthMm"], 185.5)
            self.assertEqual(hashlib.sha256((self.folder/"ورق.dxf").read_bytes()).hexdigest(), flat["sha256"])
            back = await self.call(client, "live_history", revision=applied["revision"], action="undo")
            await self.call(client, "live_snapshot", revision=back["revision"], output="undo.zasm")
            original = await self.call(client, "unfold", input="undo.zasm", id=1)
            self.assertEqual(original["bends"], base["bends"])

    async def test_section_analysis(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            start = await self.call(client, "live_state")
            sample = await self.call(client, "sample", name="machining", output="plate.zasm")
            loaded = await self.call(client, "live_propose", revision=start["revision"],
                                     input="plate.zasm", expectedSha256=sample["sha256"], apply=True)
            revision = loaded["revision"]
            snap = await self.call(client, "live_snapshot", revision=revision, output="source.zasm")
            source = {"input": "source.zasm", "expectedSha256": snap["sha256"], "axis": "Z", "id": 1}
            async with self.connect(token, read_only=True) as reader:
                low = await self.call(reader, "section", **source, offsetMm=8, contours=True)
                profile = await self.call(reader, "section_study", **source, samples=16)
                self.assertEqual(len(low["parts"][0]["contours"]), 6)
                self.assertEqual(profile["minOccupiedSample"], 12)
                self.assertAlmostEqual(profile["volumeErrorPercent"], 0, places=5)
            sheet = await self.call(client, "section_export", **source, offsetMm=11.5, output="نقشه.svg")
            self.assertLess(sheet["areaMm2"], low["areaMm2"])
            report = await self.call(client, "section_study_export", **source, samples=16, output="profile.csv")
            for name, result in [("نقشه.svg", sheet), ("profile.csv", report)]:
                self.assertEqual(hashlib.sha256((self.folder / name).read_bytes()).hexdigest(), result["sha256"])
            await self.call(client, "section_export", error=True, **source, offsetMm=90, output="empty.dxf")
            self.assertFalse((self.folder / "empty.dxf").exists())
            self.assertEqual((await self.call(client, "live_state"))["revision"], revision)

    async def test_machining(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            start = await self.call(client, "live_state")
            sample = await self.call(client, "sample", name="machining", output="plate.zasm")
            loaded = await self.call(client, "live_propose", revision=start["revision"],
                                     input="plate.zasm", expectedSha256=sample["sha256"], apply=True)
            self.assertEqual(loaded["parts"], 5)
            rev = loaded["revision"]
            snap = await self.call(client, "live_snapshot", revision=rev, output="stock.zasm")
            source = {"input": "stock.zasm", "expectedSha256": snap["sha256"]}
            async with self.connect(token, read_only=True) as reader:
                base = await self.call(reader, "features", **source, id=1)
                self.assertEqual(len(base["cuts"]), 6)
                self.assertAlmostEqual(base["baseVolumeMm3"], 120*78*16, places=5)
                self.assertIn("CutTop.mount2", base["anchors"])
            await self.call(client, "machine", **source, id=1, output="bad.zasm", error=True,
                            actions=[{"op":"suppress", "key":"mount2", "suppressed":True}])
            self.assertFalse((self.folder / "bad.zasm").exists())
            cut = await self.call(client, "machine", **source, id=1, output="angle.zasm",
                                  actions=[{"op":"update", "key":"guide", "angle":12},
                                           {"op":"move", "key":"mount2", "position":1}])
            wide = await self.call(client, "configure", input="angle.zasm", expectedSha256=cut["sha256"],
                                   parameters=[{"name":"span", "value":144}], output="wide.zasm")
            distance = await self.call(client, "measure", input="wide.zasm",
                                       **{"from":{"id":2,"anchor":"Shoulder"}, "to":{"id":3,"anchor":"Shoulder"}})
            self.assertAlmostEqual(distance["distanceMm"], 120)
            after = await self.call(client, "live_propose", revision=rev, input="wide.zasm",
                                    expectedSha256=wide["sha256"], apply=True)
            self.assertAlmostEqual(after["massG"], wide["massG"], places=5)
            await self.call(client, "live_snapshot", revision=after["revision"], output="final.zasm")
            result = await self.call(client, "features", input="final.zasm", id=1)
            self.assertEqual(result["cuts"][0]["key"], "mount2")
            self.assertEqual(result["cuts"][0]["x"], 60)
            self.assertEqual(result["cuts"][2]["angle"], 12)
            back = await self.call(client, "live_history", revision=after["revision"], action="undo")
            await self.call(client, "live_snapshot", revision=back["revision"], output="before.zasm")
            restored = await self.call(client, "features", input="before.zasm", id=1)
            self.assertEqual(restored["cuts"], base["cuts"])

    async def test_linked_dimensions(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            start = await self.call(client, "live_state")
            sample = await self.call(client, "sample", name="parameters", output="housing.zasm")
            loaded = await self.call(client, "live_propose", revision=start["revision"],
                                     input="housing.zasm", expectedSha256=sample["sha256"], apply=True)
            self.assertEqual(loaded["parts"], 9)
            rev = loaded["revision"]
            snap = await self.call(client, "live_snapshot", revision=rev, output="linked.zasm")
            source = {"input": "linked.zasm", "expectedSha256": snap["sha256"]}
            async with self.connect(token, read_only=True) as reader:
                original = await self.call(reader, "parameters", **source, id=2)
                self.assertEqual(original["parameters"], loaded["parameters"])
                self.assertAlmostEqual(original["parts"][0]["fields"]["bore"], 24.3)
                study = await self.call(reader, "variants", **source, pair={"a": 1, "b": 2},
                                        variants=[{"name": str(d), "values": [{"name": "shaft_d", "value": d},
                                                  {"name": "clearance", "value": .2}]} for d in (20, 28)])
                self.assertTrue(study["complete"])
                self.assertAlmostEqual(study["rows"][1]["pair"]["gapMm"], .2)
            self.assertEqual((await self.call(client, "live_state"))["revision"], rev)
            chosen = await self.call(client, "configure", **source, output="wide.zasm",
                                     parameters=study["rows"][1]["values"])
            self.assertAlmostEqual(chosen["massG"], study["rows"][1]["massG"])
            after = await self.call(client, "live_propose", revision=rev, input="wide.zasm",
                                    expectedSha256=chosen["sha256"], apply=True)
            self.assertEqual(after["parameters"], chosen["parameters"])
            self.assertAlmostEqual(after["massG"], chosen["massG"])
            await self.call(client, "live_snapshot", revision=after["revision"], output="check.zasm")
            check = await self.call(client, "parameters", input="check.zasm")
            self.assertEqual(check["parts"][0]["fields"]["length"], 28)
            for i in (1, 2):
                self.assertAlmostEqual(check["parts"][i]["fields"]["bore"], 28.4)
            back = await self.call(client, "live_history", revision=after["revision"], action="undo")
            self.assertEqual(back["parameters"], original["parameters"])
            self.assertAlmostEqual(back["massG"], loaded["massG"])

    async def test_alignment(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            rev = (await self.call(client, "live_state"))["revision"]
            initial = await self.snapshot(client, rev, "base.zasm", 28)
            # Leave 12 mm between the carriage's right side and the right stop.
            rules = dict(id=6, targetId=5, X=dict(source="max", target="min", gapMm=-12))
            request = dict(input="base.zasm", expectedSha256=initial, alignment=rules)
            async with self.connect(token, read_only=True) as reader:
                preview = await self.call(reader, "definition", id=6, **request)
            summary = preview["alignment"]
            self.assertEqual(summary["worldDeltaMm"], [60, 0, 0])
            self.assertEqual(summary["X"]["actualGapMm"], -12)
            self.assertEqual(summary["movedIds"], [6, 7, 8, 9, 10, 11])
            saved = await self.call(client, "edit", output="aligned.zasm", **request)
            self.assertEqual(saved["alignment"], summary)
            self.assertEqual((await self.call(client, "live_state"))["revision"], rev)
            applied = await self.call(client, "live_propose", revision=rev, input=saved["output"],
                                      expectedSha256=saved["sha256"], apply=True)
            current = await self.snapshot(client, applied["revision"], "applied.zasm", 28)
            self.assertEqual(current, saved["sha256"])
            back = await self.call(client, "live_history", revision=applied["revision"], action="undo")
            self.assertEqual(await self.snapshot(client, back["revision"], "undo.zasm", 28), initial)

    async def test_rotation(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            rev = (await self.call(client, "live_state"))["revision"]
            initial = await self.snapshot(client, rev, "base.zasm", 28)
            # The rotating arm uses a hole at the hinge, away from its origin.
            request = dict(input="base.zasm", expectedSha256=initial,
                           rotation=dict(id=8, frame="world", axis="Z", degrees=30, pivot="attachment"))
            async with self.connect(token, read_only=True) as reader:
                preview = await self.call(reader, "definition", **request)
            report = preview["rotation"]
            self.assertEqual(report["movedIds"], [8, 9, 10, 11])
            self.assertEqual(report["parentOffsetMm"], report["beforeParentOffsetMm"])
            self.assertNotEqual(report["afterOriginMm"], report["beforeOriginMm"])
            candidate = await self.call(client, "edit", output="turn.zasm", **request)
            self.assertEqual(candidate["rotation"], report)
            self.assertEqual(candidate["parts"][7]["travel"], 42)
            self.assertEqual((await self.call(client, "live_state"))["revision"], rev)
            applied = await self.call(client, "live_propose", revision=rev, input=candidate["output"],
                                      expectedSha256=candidate["sha256"], apply=True)
            self.assertNotEqual(applied["revision"], rev)
            current = await self.snapshot(client, applied["revision"], "turned.zasm", 28)
            self.assertEqual(current, candidate["sha256"])
            back = await self.call(client, "live_history", revision=applied["revision"], action="undo")
            self.assertEqual(await self.snapshot(client, back["revision"], "undo.zasm", 28), initial)

    async def test_translation(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            state = await self.call(client, "live_state")
            rev = state["revision"]
            initial = await self.snapshot(client, rev, "base.zasm", 28)
            # Changing the carriage's attachment offset translates all six
            # dependent bodies together, without changing its slider travel.
            move = dict(id=6, frame="world", deltaMm=[7.5, 0, 0])
            request = dict(input="base.zasm", translation=move, expectedSha256=initial)
            async with self.connect(token, read_only=True) as reader:
                preview = await self.call(reader, "definition", id=6, **request)
            summary = preview["translation"]
            self.assertEqual(summary["movedIds"], [6, 7, 8, 9, 10, 11])
            self.assertEqual(summary["parentOffsetMm"], [-40.5, 24, 0])
            saved = await self.call(client, "edit", output="shift.zasm", **request)
            self.assertEqual(saved["translation"], summary)
            self.assertEqual((await self.call(client, "live_state"))["revision"], rev)
            applied = await self.call(client, "live_propose", revision=rev, input=saved["output"],
                                      expectedSha256=saved["sha256"], apply=True)
            self.assertNotEqual(applied["revision"], rev)
            current = await self.snapshot(client, applied["revision"], "applied.zasm", 28)
            self.assertEqual(current, saved["sha256"])
            back = await self.call(client, "live_history", revision=applied["revision"], action="undo")
            self.assertEqual(await self.snapshot(client, back["revision"], "undo.zasm", 28), initial)

    async def test_edit_and_history(self):
        async with self.editor("edit") as token, self.connect(token) as client:
            state = await self.call(client, "live_state")
            self.assertEqual(state["access"], "edit")
            rev = state["revision"]
            self.assertIsInstance(rev, str)
            self.assertTrue(rev)
            initial = await self.snapshot(client, rev, "base.zasm", 28)
            for name in ("base.zasm", "../outside.zasm", "wrong.step"):
                await self.call(client, "live_snapshot", revision=rev, output=name, error=True)
            self.assertFalse((self.folder.parent / "outside.zasm").exists())
            self.assertFalse((self.folder / "wrong.step").exists())
            move = await self.call(client, "joint", input="base.zasm", expectedSha256=initial,
                                   id=6, value=90, output="extended.zasm")
            pair = await self.call(client, "pair", input="extended.zasm", a=6, b=5)
            self.assertAlmostEqual(pair["gapMm"], 10, places=4)
            (self.folder / "broken.zasm").write_text("{}", encoding="ascii")
            await self.call(client, "live_propose", revision=rev, input="broken.zasm",
                            apply=True, error=True)
            await self.call(client, "live_propose", revision=rev, input="extended.zasm",
                            expectedSha256=initial, apply=True, error=True)
            self.assertFalse((await self.call(client, "live_state"))["canUndo"])
            applied = await self.call(client, "live_propose", revision=rev, input="extended.zasm",
                                      expectedSha256=move["sha256"], apply=True)
            self.assertTrue(applied["canUndo"])
            self.assertFalse(applied["pendingProposal"])
            self.assertNotEqual(applied["revision"], rev)
            # A second host must see this edit and cannot commit from the old revision.
            async with self.connect(token) as peer:
                self.assertEqual((await self.call(peer, "live_state"))["revision"], applied["revision"])
                await self.call(peer, "live_history", revision=rev, action="undo", error=True)
                await self.call(peer, "live_propose", revision=rev, input="base.zasm", apply=True, error=True)
                await self.call(peer, "live_snapshot", revision=rev, output="stale.zasm", error=True)
            self.assertFalse((self.folder / "stale.zasm").exists())
            await self.snapshot(client, applied["revision"], "applied.zasm", 90)
            back = await self.call(client, "live_history", revision=applied["revision"], action="undo")
            self.assertTrue(back["canRedo"])
            self.assertFalse(back["canUndo"])
            await self.snapshot(client, back["revision"], "undo.zasm", 28)
            again = await self.call(client, "live_history", revision=back["revision"], action="redo")
            self.assertFalse(again["canRedo"])
            await self.snapshot(client, again["revision"], "redo.zasm", 90)
            self.assertEqual(hashlib.sha256((self.folder / "base.zasm").read_bytes()).hexdigest(), initial)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("agent", type=Path)
    options = parser.parse_args()
    EDITOR = options.editor.resolve(strict=True)
    AGENT = options.agent.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
