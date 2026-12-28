"""Offline browser tests for the SCARA lab. Requires Playwright and Chromium.

python -B tests/scara_lab.py path/to/zerix-cli path/to/zerix-agent
"""
import argparse
import csv
import json
import math
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from playwright.sync_api import expect, sync_playwright


ROOT = Path(__file__).resolve().parents[1]
LAB = ROOT / "labs" / "scara" / "index.html"
TIMES = [0, .5, 1.8, 2, 2.2, 3.5, 4]


class ScaraLab(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        p = sync_playwright().start()
        cls.addClassCleanup(p.stop)
        cls.browser = p.chromium.launch(executable_path=options.chromium)
        cls.addClassCleanup(cls.browser.close)

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="Zerix SCARA ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        shutil.copyfile(ROOT / "examples" / "robot.zasm", self.root / "robot.zasm")

    def open_lab(self, width=1366, height=900):
        context = self.browser.new_context(viewport={"width": width, "height": height},
                                           offline=True, accept_downloads=True)
        self.addCleanup(context.close)
        page = context.new_page()
        page.set_default_timeout(5000)
        self.page = page
        self.errors = []
        page.on("pageerror", lambda exc: self.errors.append(str(exc)))
        page.on("request", lambda r: self.errors.append(r.url) if r.url.startswith(("http:", "https:")) else None)
        page.set_content(LAB.read_text(encoding="utf-8"))
        self.rows = page.locator("#keys tbody tr")
        self.assertEqual(self.rows.count(), 7, self.errors)
        self.assertEqual(page.locator("html").get_attribute("dir"), "rtl")
        self.check_layout()
        if options.screenshots:
            options.screenshots.mkdir(parents=True, exist_ok=True)
            page.screenshot(path=options.screenshots / f"scara-{width}.png", full_page=True)
        return page

    def check_layout(self):
        self.assertTrue(self.page.evaluate("document.documentElement.scrollWidth <= window.innerWidth"))
        self.assertEqual(self.errors, [])

    def download(self, button, suffix):
        with self.page.expect_download() as event:
            self.page.locator("#" + button).click()
        item = event.value
        self.assertTrue(item.suggested_filename.lower().endswith(suffix))
        path = self.root / (button + suffix)
        item.save_as(path)
        return json.loads(path.read_bytes())

    def pose(self, index, t):
        p = subprocess.run([CLI, "assembly", "sequence", "robot.zasm", "download.zmotion",
                            str(t), f"pose-{index}.zasm"], cwd=self.root, capture_output=True, timeout=60)
        self.assertEqual(p.returncode, 0, (p.stderr, p.stdout[:500]))
        return json.loads(p.stdout)["parts"]

    def verify_pose(self, parts, xyz, yaw, tolerance=1e-5):
        self.assertEqual((parts[13]["id"], parts[15]["id"]), (14, 16))
        wrist = parts[13]["originMm"]
        self.assertLess(math.dist(wrist, xyz), tolerance)
        # The right jaw is offset 16 mm along the wrist's local X and 20 down.
        # Check its actual pose rather than adding the commanded angles.
        angle = math.radians(yaw)
        jaw = (xyz[0]+16*math.cos(angle), xyz[1]+16*math.sin(angle), xyz[2]-20)
        self.assertLess(math.dist(parts[15]["originMm"], jaw), 2*tolerance)

    def test_default_cycle_roundtrip(self):
        page = self.open_lab()
        clip = self.download("download", ".zmotion")
        self.assertEqual((clip["schema"], clip["seconds"]), ("zerix.motion/1", 4))
        self.assertEqual(sorted(t["joint"] for t in clip["tracks"]), [5, 9, 13, 14])
        for track in clip["tracks"]:
            self.assertEqual([key["time"] for key in track["keys"]], TIMES)
        for i, t in enumerate(TIMES):
            self.rows.nth(i).click()
            self.assertAlmostEqual(float(page.locator("#time").input_value()), t)
            x, y, z, yaw = [float(page.locator("#"+k).input_value()) for k in ("x", "y", "z", "yaw")]
            self.assertTrue(39 <= z <= 74)
            # The UI may round positions to one decimal place.
            self.verify_pose(self.pose(i, t), (x, y, z), yaw, tolerance=.075)
        self.check_layout()

    def test_invalid_point_and_both_elbow_solutions(self):
        page = self.open_lab(375, 812)
        for x, y in ((0, 0), (185, 80)):
            page.locator("#x").fill(str(x))
            page.locator("#y").fill(str(y))
            for button in ("apply", "download", "batch"):
                self.assertTrue(page.locator("#"+button).is_disabled(), button)
        self.check_layout()
        point = (150, -40, 56)
        for sign in (-1, 1):
            self.rows.first.click()
            for field, value in zip(("x", "y", "z", "yaw"), (*point, 25)):
                page.locator("#"+field).fill(str(value))
            page.locator("#branch").select_option(str(sign))
            page.locator("#apply").click()
            self.download("download", ".zmotion")
            parts = self.pose(sign, 0)
            self.verify_pose(parts, point, 25)
            self.assertGreater(sign*parts[8]["travel"], 0)
        self.check_layout()

    def test_retime_insert_delete_play_reset(self):
        page = self.open_lab()
        self.assertFalse(page.locator("#time").is_editable())
        self.rows.nth(1).click()
        page.locator("#insert").click()
        self.assertEqual(self.rows.count(), 8)
        self.assertAlmostEqual(float(page.locator("#time").input_value()), 1.15)
        for t in ("0.5005", "1.8"):
            page.locator("#time").fill(t)
            self.assertTrue(page.locator("#apply").is_disabled())
            self.assertTrue(page.locator("#download").is_disabled())
        page.locator("#time").fill("1.2")
        page.locator("#apply").click()
        clip = self.download("download", ".zmotion")
        for track in clip["tracks"]:
            self.assertEqual(track["keys"][2]["time"], 1.2)
        self.verify_pose(self.pose(1, 1.2), (185, 0, 74), 0)
        page.locator("#remove").click()
        self.assertEqual(self.rows.count(), 7)
        page.locator("#play").click()
        expect(page.locator("#seek")).not_to_have_value("0.5", timeout=2500)
        self.assertGreater(float(page.locator("#seek").input_value()), .5)
        self.assertTrue(page.locator("#x").is_disabled())
        page.locator("#play").click()
        self.assertTrue(page.locator("#x").is_enabled())
        page.locator("#reset").click()
        self.assertEqual(float(page.locator("#seek").input_value()), 0)
        self.check_layout()

    def test_agent_batch_with_edited_key(self):
        page = self.open_lab()
        self.rows.nth(3).click()
        page.locator("#z").fill("58")
        page.locator("#apply").click()
        motion = self.download("download", ".zmotion")
        batch = self.download("batch", ".json")
        self.assertEqual([s["name"] for s in batch["steps"]], [
            "zerix_sample", "zerix_keyframes", "zerix_sequence_export", "zerix_trace_export"])
        p = subprocess.run([AGENT, "--workspace", self.root, "batch"], cwd=self.root,
                           input=(self.root/"batch.json").read_bytes(), capture_output=True, timeout=180)
        self.assertEqual(p.returncode, 0, (p.stderr, p.stdout[-500:]))
        self.assertTrue(json.loads(p.stdout)["ok"])
        self.assertEqual(json.loads((self.root/"arm.zmotion").read_bytes()), motion)
        self.assertEqual((self.root/"arm.glb").read_bytes()[:4], b"glTF")
        with (self.root/"path.csv").open(newline="", encoding="utf-8-sig") as file:
            rows = list(csv.DictReader(file))
        self.assertEqual(len(rows), 81)
        self.assertEqual(float(rows[40]["Time s"]), 2)
        self.assertAlmostEqual(float(rows[40]["Z mm"]), 58)
        self.check_layout()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cli", type=Path)
    parser.add_argument("agent", type=Path)
    parser.add_argument("--chromium", default=shutil.which("chromium"))
    parser.add_argument("--screenshots", type=Path)
    options = parser.parse_args()
    CLI = options.cli.resolve(strict=True)
    AGENT = options.agent.resolve(strict=True)
    unittest.main(argv=[__file__], verbosity=2)
