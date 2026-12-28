"""Reproduce the Dash lab and exercise its offline timeline in an optional browser."""
import argparse
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import unittest

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
LAB = ROOT / "labs" / "guard"
SPEC = importlib.util.spec_from_file_location("build_guard", LAB / "build.py")
lab = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(lab)


class GuardLab(unittest.TestCase):
    def test_artifact(self):
        html = (LAB / "index.html").read_text(encoding="utf-8")
        saved = json.loads((LAB / "guard.json").read_bytes())
        lab.verify(saved)
        self.assertEqual(html, lab.render(html, saved))
        self.assertEqual(json.loads(lab.DATA.search(html)[2]), saved)
        with self.assertRaises(ValueError):
            lab.verify(dict(saved, firstHit=.603))
        with self.assertRaises(ValueError):
            lab.verify(dict(saved, resolved=False))
        with self.assertRaises(ValueError):
            lab.verify(dict(saved, probes=[dict(point, gapMm=0) for point in saved["probes"]]))

    def test_fresh_results(self):
        report = lab.measure(CLI)
        self.assertAlmostEqual(report["probes"][0]["gapMm"], 32)
        self.assertLess(report["bracketMs"], .1)

    def test_analytic_geometry(self):
        self.assertEqual(lab.reference(.600), (2, 0))
        self.assertEqual(lab.reference(.602), (0, 0))
        self.assertEqual(lab.reference(.605), (0, 160))
        self.assertEqual(lab.reference(.608), (0, 0))
        self.assertEqual(lab.reference(.610), (2, 0))
        # Verify the neighboring uniform samples and an interior pose against
        # Zerix's separate assembly-pair command, without writing into examples.
        import tempfile
        import shutil
        with tempfile.TemporaryDirectory() as work:
            for filename in ("dash.zasm", "dash.zmotion"):
                shutil.copyfile(ROOT / "examples" / filename, Path(work) / filename)
            for i, t in enumerate((.600, .602, .605, .608, .610)):
                pose = f"pose{i}.zasm"
                subprocess.run([CLI, "assembly", "sequence", "dash.zasm", "dash.zmotion",
                                str(t), pose], cwd=work, capture_output=True, check=True, timeout=60)
                pair = json.loads(subprocess.check_output([CLI, "assembly", "pair", pose, "2", "3"],
                                                         cwd=work, timeout=60))
                gap, volume = lab.reference(t)
                self.assertAlmostEqual(pair["gapMm"], gap, places=5)
                self.assertAlmostEqual(pair["overlapMm3"], volume, places=5)

    def test_interaction(self):
        if not BROWSER:
            self.skipTest("Pass --browser /path/to/chromium to run browser tests.")
        from playwright.sync_api import expect, sync_playwright
        with sync_playwright() as pw:
            browser = pw.chromium.launch(executable_path=BROWSER)
            try:
                for width in (375, 1400):
                    page = browser.new_page(viewport={"width": width, "height": 940}, offline=True)
                    errors = []
                    page.on("pageerror", lambda exc: errors.append(str(exc)))
                    page.on("request", lambda r: errors.append(r.url))
                    page.set_content((LAB / "index.html").read_text(encoding="utf-8"))
                    def read(name):
                        return page.locator("#" + name).text_content()
                    self.assertEqual(read("volume"), "160.000 mm³")
                    self.assertEqual(read("phase"), "تداخل")
                    self.assertIn("بدون", read("sampleResult"))
                    for id_ in ("before", "after"):
                        page.click("#" + id_)
                        self.assertEqual(read("gap"), "2.000 mm")
                    page.select_option("#samples", "120")
                    self.assertIn("۱ نمونه", read("sampleResult"))
                    page.click("#after")
                    self.assertEqual(read("volume"), "160.000 mm³")
                    page.click("#start")
                    self.assertEqual(read("phase"), "تماس")
                    page.locator("#time").press("ArrowRight")
                    self.assertEqual(read("volume"), "8.000 mm³")
                    page.click("#guardJump")
                    self.assertIn(read("volume"), ("4.062 mm³", "4.063 mm³"))
                    page.click("summary")
                    self.assertEqual(page.locator("#probes .selected").count(), 1)
                    page.locator("#probes button").first.click()
                    self.assertEqual(read("gap"), "32.000 mm")
                    self.assertEqual(page.locator("#full").get_attribute("aria-pressed"), "true")
                    page.click("#zoom")
                    self.assertEqual(read("volume"), "160.000 mm³")
                    page.click("#play")
                    expect(page.locator("#volume")).to_have_text("0.000 mm³")
                    page.click("#peak")
                    self.assertEqual(read("play"), "پخش آهسته")
                    self.assertTrue(page.evaluate("document.documentElement.scrollWidth <= window.innerWidth"))
                    self.assertEqual(errors, [])
                    page.close()
            finally:
                browser.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cli", type=Path)
    parser.add_argument("--browser")
    args = parser.parse_args()
    CLI = args.cli.resolve(strict=True)
    BROWSER = args.browser
    unittest.main(argv=[__file__], verbosity=2)
