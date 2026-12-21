"""Optional end-to-end check using the official MCP Python SDK.

Run python tests/mcp_client.py /path/to/zerix-agent [--blender /path/to/blender].
The agent, its companion binaries and the Blender worker should be installed together.
"""
import argparse
import base64
from contextlib import asynccontextmanager
from datetime import timedelta
import json
import math
from pathlib import Path
import struct
import tempfile
import unittest

from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client


class MCPClient(unittest.IsolatedAsyncioTestCase):
    @asynccontextmanager
    async def connect(self, folder, *options):
        args = ["--workspace", str(folder), *options]
        if BLENDER:
            args.extend(["--blender", str(BLENDER)])
        server = StdioServerParameters(command=str(AGENT), args=args)
        async with stdio_client(server) as (reader, writer):
            async with ClientSession(reader, writer, read_timeout_seconds=timedelta(minutes=4)) as session:
                hello = await session.initialize()
                self.assertIsNotNone(hello.capabilities.tools)
                self.assertIsNotNone(hello.capabilities.resources)
                await session.send_ping()
                yield session

    async def call(self, session, tool, *, error=False, **args):
        reply = await session.call_tool("zerix_" + tool, args)
        self.assertEqual(reply.isError, error, (tool, reply.content[:1]))
        self.assertTrue(reply.content)
        self.assertEqual(reply.content[0].type, "text")
        if error:
            self.assertTrue(reply.content[0].text.strip())
            return
        data = json.loads(reply.content[0].text)
        self.assertEqual(data, reply.structuredContent)
        self.assertIs(data["ok"], True)
        return data

    def check_png(self, path):
        data = path.read_bytes()
        self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual(data[12:16], b"IHDR")
        width, height = struct.unpack(">II", data[16:24])
        self.assertGreater(min(width, height), 32)
        self.assertEqual(data[-8:-4], b"IEND")

    async def test_host_workflow(self):
        with tempfile.TemporaryDirectory(prefix="Zerix MCP ") as tmp:
            workspace = Path(tmp) / "طرح آزمایشی"
            workspace.mkdir()
            original = workspace / "پایه.zasm"
            revision = workspace / "revised.zasm"
            async with self.connect(workspace) as session:
                tools = (await session.list_tools()).tools
                names = {t.name for t in tools}
                self.assertEqual(len(names), len(tools))
                for name in ("design", "edit", "inspect", "mass", "sample", "study",
                             "convert", "viewport", "render"):
                    self.assertIn("zerix_" + name, names)
                for tool in tools:
                    self.assertEqual(tool.inputSchema["type"], "object")
                    self.assertTrue(tool.description)
                resources = (await session.list_resources()).resources
                uris = {str(r.uri): r.uri for r in resources}
                self.assertIn("zerix://guide", uris)
                guide = await session.read_resource(uris["zerix://guide"])
                self.assertTrue(guide.contents[0].text.strip())

                prompts = await session.list_prompts()
                self.assertIn("review_assembly", [item.name for item in prompts.prompts])
                review = await session.get_prompt("review_assembly", {"input":original.name})
                self.assertIn("zerix_mass", review.messages[0].content.text)
                parts = [
                    {"name": "Base", "density": 2.7,
                     "shape": {"kind": "Plate", "length": 80, "width": 40,
                               "height": 12, "fillet": 0, "count": 0}},
                    {"name": "Collar", "density": 2.7, "parentId": 1, "mate": "Stack",
                     "rgb": "6699ee", "shape": {"kind": "Cylinder", "length": 28,
                                                "height": 20, "bore": 6}},
                ]
                await self.call(session, "design", title="Bench", output=original.name, parts=parts)
                initial = original.read_bytes()
                before = await self.call(session, "inspect", input=original.name)
                self.assertEqual(before["solids"], 2)
                self.assertAlmostEqual(before["parts"][1]["originMm"][2], 12, places=5)

                # Invalid calls must leave the session and the input usable.
                await self.call(session, "design", output=original.name, parts=parts, error=True)
                await self.call(session, "inspect", input=42, error=True)
                await self.call(session, "convert", input=original.name, output="../outside.step", error=True)
                self.assertFalse((workspace.parent / "outside.step").exists())
                await self.call(session, "edit", input=original.name, output=revision.name,
                                parts=[{"id": 1, "shape": {"height": 20}}])
                self.assertEqual(original.read_bytes(), initial)
                after = await self.call(session, "inspect", input=revision.name)
                self.assertAlmostEqual(after["parts"][1]["originMm"][2], 20, places=5)
                mass = await self.call(session, "mass", input=revision.name)
                volume = 80 * 40 * 20 + math.pi * (14**2 - 3**2) * 20
                self.assertAlmostEqual(mass["massG"], volume * 2.7 / 1000, places=5)

                await self.call(session, "convert", input=revision.name, output="bench.step")
                step = await self.call(session, "inspect", input="bench.step")
                self.assertEqual(step["solids"], 2)
                self.assertAlmostEqual(step["volumeMm3"], volume, delta=0.01)
                await self.call(session, "viewport", input=revision.name, output="preview.png")
                self.check_png(workspace / "preview.png")
                image = await session.call_tool("zerix_image", {"input":"preview.png"})
                self.assertFalse(image.isError)
                self.assertEqual(image.content[1].type, "image")
                self.assertEqual(base64.b64decode(image.content[1].data), (workspace / "preview.png").read_bytes())
                if BLENDER:
                    await self.call(session, "render", input=revision.name, output="studio.png")
                    self.check_png(workspace / "studio.png")

                await self.call(session, "sample", name="stage", output="table.zasm")
                study = await self.call(session, "study", input="table.zasm", joint=6,
                                        moving=6, fixed=5, samples=12)
                self.assertEqual((study["contacts"], study["interferences"]), (1, 1))
                self.assertEqual(study["rows"][-2]["state"], "Contact")
                self.assertAlmostEqual(study["rows"][-2]["value"], 100)
                self.assertAlmostEqual(study["maxOverlapMm3"], 6961.37167, places=4)

            # A second host can consume the saved design with no write tools.
            async with self.connect(workspace, "--read-only") as session:
                names = {t.name for t in (await session.list_tools()).tools}
                self.assertIn("zerix_mass", names)
                self.assertFalse(names & {"zerix_design", "zerix_edit", "zerix_convert",
                                          "zerix_render", "zerix_viewport", "zerix_sample"})
                saved = await self.call(session, "mass", input=revision.name)
                self.assertAlmostEqual(saved["massG"], mass["massG"])
            self.assertEqual(original.read_bytes(), initial)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path)
    parser.add_argument("--blender", type=Path)
    options = parser.parse_args()
    AGENT = options.agent.resolve(strict=True)
    BLENDER = options.blender.resolve(strict=True) if options.blender else None
    unittest.main(argv=[__file__], verbosity=2)
