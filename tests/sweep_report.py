"""Offline and real-agent motion report checks. Optional --browser requires Playwright and Chromium."""
import argparse
import base64
from hashlib import sha256
from html import unescape
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[1]
AI = ROOT / "services" / "ai"
sys.path.insert(0, str(AI))
sys.dont_write_bytecode = True
import sweep
from zerix_ai import ZerixError

AGENT = None
BROWSER = None


def example():
    return {
        "ok": True, "complete": True, "truncated": False, "seconds": 2, "samples": 3, "clearanceMm": 1,
        "parts": [{"id": i+1, "name": name} for i, name in enumerate(["میز", "Plate", "A"])],
        "pairs": 3, "checked": 4, "skipped": 2, "reused": 3, "eventCount": 3,
        "contacts": 3, "errors": 0, "near": 1, "interferences": 1,
        "frames": [{"time": i, "contacts": 1, "errors": 0, "near": int(i == 0),
                    "interferences": int(i == 1)} for i in range(3)],
        "events": [
            {"a": 2, "b": 3, "state": "Interference", "first": 1, "last": 1,
             "time": 1, "hits": 1, "gapMm": 0, "overlapMm3": 123.4},
            {"a": 1, "b": 2, "state": "Contact", "first": 0, "last": 2,
             "time": 0, "hits": 3, "gapMm": 0, "overlapMm3": 0},
            {"a": 2, "b": 3, "state": "Near", "first": 0, "last": 0,
             "time": 0, "hits": 1, "gapMm": .5, "overlapMm3": 0},
        ]}


def payload(page):
    return json.loads(unescape(page.split('<template id="data">', 1)[1].split('</template>', 1)[0]))


class SweepStudy(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix گزارش ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.client = Mock()

    def save(self, data):
        self.client.call.return_value = data
        result = sweep.sweep(self.client, self.root, "base.zasm", 3, 1)
        return Path(result["html"]).read_text(encoding="utf-8")

    def test_bounded_request_and_inert_text(self):
        data = self.client.call.return_value = example()
        source = 'gear</script><img src=x>.zasm'
        clip = '"><script>alert(1)</script>.zmotion'
        data["parts"][0]["name"] = '</template><script>alert("123")</script>&\n'
        result = sweep.sweep(self.client, self.root, source, 3, 1, clip)
        self.client.call.assert_called_once_with("zerix_sweep", {
            "input": source, "clip": clip, "samples": 3, "clearanceMm": 1})
        self.assertTrue(result["sampledOnly"])
        self.assertEqual(result["eventCount"], 3)
        page = Path(result["html"]).read_text(encoding="utf-8")
        self.assertEqual(payload(page)["parts"], data["parts"])
        self.assertEqual(page.count("<script>"), 1)
        self.assertNotIn("<img", page)
        self.assertNotIn("innerHTML", page)
        code = page.split("<script>", 1)[1].split("</script>", 1)[0]
        digest = base64.b64encode(sha256(code.encode()).digest()).decode()
        self.assertIn(f"script-src 'sha256-{digest}'", page)
        self.assertIn("برخورد بین دو نمونه", page)

    def test_clear_and_truncated_error_reports(self):
        data = example()
        data["truncated"] = True
        data["complete"] = False
        data["near"], data["errors"] = 0, 1
        data["frames"][0].update(near=0, errors=1)
        data["events"][2].update(state="Error", gapMm=None, overlapMm3=None, error="مشکل")
        del data["events"][1]
        html = self.save(data)
        self.assertIn("بررسی ناقص", html)
        self.assertIn("فهرست رویدادها کوتاه شده", html)
        self.assertEqual(payload(html)["events"], data["events"])
        data = example()
        data.update(events=[], eventCount=0)
        for key in sweep.STATES.values():
            data[key] = 0
            for f in data["frames"]:
                f[key] = 0
        with patch.object(sweep.uuid, "uuid4", return_value=Mock(hex="fixed")):
            before = self.save(data)
            self.assertEqual(payload(before)["events"], [])
            with self.assertRaises(FileExistsError):
                self.save(data)
            self.assertEqual((self.root / "sweep-fixed.html").read_text(encoding="utf-8"), before)

    def test_reject_inconsistent_reports_and_bad_arguments(self):
        for samples, clearance in [(1, 0), (122, 1), (2, -1), (2, float("nan")), (2, 1001)]:
            with self.assertRaises(ValueError):
                sweep.sweep(self.client, self.root, "base.zasm", samples, clearance)
        self.client.call.assert_not_called()
        for field, value in [("samples", 4), ("parts", []), ("seconds", 1), ("errors", 1),
                             ("checked", 1), ("clearanceMm", 0), ("eventCount", 100), ("events", [])]:
            with self.assertRaises(ZerixError):
                self.save(dict(example(), **{field:value}))
        for change in ({"state":"<svg>"}, {"time":0}, {"first":0}, {"hits":2}, {"a":3}, {"b":4},
                       {"gapMm":-1}, {"overlapMm3":float("inf")}, {"time":.1}):
            data = example()
            data["events"][0].update(change)
            with self.assertRaises(ZerixError):
                self.save(data)
        self.assertFalse(list(self.root.iterdir()))

    def test_agent(self):
        if not AGENT:
            self.skipTest("Pass an optional zerix-agent executable for real analysis.")
        model = self.root / "stage.zasm"
        clip = self.root / "تصادم.zmotion"
        model.write_bytes((ROOT / "examples" / model.name).read_bytes())
        plan = json.loads((ROOT / "examples/stage.zmotion").read_bytes())
        plan["tracks"][0]["keys"] = [{"time":0,"value":10},{"time":2,"value":110},{"time":4,"value":10}]
        clip.write_text(json.dumps(plan), encoding="utf-8")
        before = {p:p.read_bytes() for p in (model, clip)}
        command = [sys.executable, "-B", str(AI / "sweep.py"), str(self.root),
                   "--agent", str(AGENT), "--input", model.name]
        default = json.loads(subprocess.check_output([*command, "--samples", "2"], timeout=180))
        self.assertEqual(default["pairs"], 105)
        self.assertNotIn("clipSha256", default)
        result = json.loads(subprocess.check_output(
            [*command, "--clip", clip.name, "--samples", "21", "--clearance", "12"], timeout=180))
        self.assertEqual(result["seconds"], 4)
        self.assertTrue(result["complete"])
        self.assertFalse(result["truncated"])
        self.assertGreater(result["reused"], 0)
        self.assertEqual(result["clipSha256"], sha256(before[clip]).hexdigest())
        self.assertEqual(result["inputSha256"], sha256(before[model]).hexdigest())
        data = payload(Path(result["html"]).read_text(encoding="utf-8"))
        crash = next(e for e in data["events"] if e["a"] == 5 and e["b"] == 6 and e["state"] == "Interference")
        self.assertAlmostEqual(crash["overlapMm3"], 6961.37167, places=4)
        self.assertEqual(crash["time"], 2)
        self.assertEqual({p:p.read_bytes() for p in before}, before)
        self.assertEqual(set(self.root.iterdir()), {*before, Path(default["html"]), Path(result["html"])})

    def test_browser(self):
        if not BROWSER:
            self.skipTest("Pass --browser to check offline interactivity.")
        from playwright.sync_api import sync_playwright
        with sync_playwright() as pw:
            browser = pw.chromium.launch(executable_path=BROWSER)
            try:
                errors = []
                for width in (375, 1366):
                    page = browser.new_page(viewport={"width":width, "height":800}, offline=True)
                    page.on("pageerror", lambda exc: errors.append(str(exc)))
                    page.on("request", lambda r: errors.append(r.url))
                    page.set_content(self.save(example()))
                    self.assertEqual(page.locator("#position").input_value(), "1")
                    self.assertEqual(page.locator("#events tr").count(), 3)
                    page.locator("#current").check()
                    self.assertEqual(page.locator("#events tr").count(), 2)
                    page.locator("#next").click()
                    self.assertEqual(page.locator("#events tr").count(), 1)
                    page.locator("#matrix .Interference").first.click()
                    self.assertEqual(page.locator("#events tr").count(), 1)
                    page.locator("#all").click()
                    page.locator("#state").select_option("Near")
                    self.assertEqual(page.locator("#events tr").count(), 1)
                    page.locator("#events button").first.click()
                    self.assertEqual(page.locator("#position").input_value(), "0")
                    page.locator("#part").select_option("1")
                    self.assertTrue(page.locator("#empty").is_visible())
                    self.assertTrue(page.evaluate("document.documentElement.scrollWidth <= window.innerWidth"))
                    page.close()
                page = browser.new_page(viewport={"width":375, "height":800}, offline=True)
                data = example()
                data["parts"].extend({"id":i, "name":f"قطعه {i}"} for i in range(4, 41))
                data.update(pairs=780, skipped=780*3-data["checked"]-data["reused"])
                page.set_content(self.save(data))
                # Both axes must stay visible when reviewing a distant pair.
                self.assertTrue(page.locator("#matrix").evaluate("""matrix => {
                    const scroller = matrix.parentElement;
                    scroller.scrollTo(200, 200);
                    const origin = scroller.getBoundingClientRect();
                    const horizontal = matrix.querySelector('.top:not(.left)').getBoundingClientRect();
                    const vertical = matrix.querySelector('.left:not(.top)').getBoundingClientRect();
                    return scroller.scrollLeft > 0 && scroller.scrollTop > 0 &&
                      Math.abs(horizontal.top - origin.top) < 1 && Math.abs(vertical.left - origin.left) < 1;
                }"""))
                self.assertTrue(page.evaluate("document.documentElement.scrollWidth <= window.innerWidth"))
                page.close()
                self.assertEqual(errors, [])
            finally:
                browser.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path, nargs="?")
    parser.add_argument("--browser", nargs="?", const=shutil.which("chromium") or "chromium")
    args, rest = parser.parse_known_args()
    AGENT = args.agent
    BROWSER = args.browser
    unittest.main(argv=[sys.argv[0], *rest], verbosity=2)
