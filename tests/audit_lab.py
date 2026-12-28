"""Offline viewer, the bundled reports and import of a third user-provided audit."""
import argparse
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import unittest

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
LAB = ROOT / "labs" / "audit"
spec = importlib.util.spec_from_file_location("build_audit", LAB/"build.py")
lab = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lab)


class AuditLab(unittest.TestCase):
    def test_artifacts(self):
        html = (LAB/"index.html").read_text(encoding="utf-8")
        reports = [json.loads((LAB/name).read_bytes())
                   for name in ["shuttle-audit.json", "shuttle-short-audit.json"]]
        self.assertEqual(html, lab.render(html, reports))
        self.assertEqual(json.loads(lab.DATA.search(html)[2]), reports)
        for report in reports:
            lab.verify(report)
            with self.assertRaises(ValueError):
                lab.verify(dict(report, complete=False))
        with self.assertRaises(ValueError):
            lab.verify(dict(reports[0], firstHit=.603))
        with self.assertRaises(ValueError):
            lab.verify(dict(reports[1], rows=[dict(row, lowerBoundMm=0) for row in reports[1]["rows"]]))

    def test_engine(self):
        before, after = lab.measure(CLI)
        self.assertEqual(before["checks"],26)
        self.assertEqual(after["clear"],9)
        for r in after["rows"]:
            if (r["a"],r["b"]) in {(2,3),(4,5)}:
                self.assertAlmostEqual(r["lowerBoundMm"],1.0078125,delta=3e-6)

    def test_browser(self):
        if not BROWSER:
            self.skipTest("Pass --browser to exercise the offline viewer with Playwright.")
        from playwright.sync_api import sync_playwright, expect
        clip = json.loads(subprocess.check_output([CLI,"assembly","audit","dash.zasm","default","moving",
                                                 "0",".1","512","8192"],cwd=ROOT/"examples"))
        clip["parts"][0]["name"] = '<b id="literal">Tag</b>'
        with sync_playwright() as pw:
            browser = pw.chromium.launch(executable_path=str(BROWSER))
            for w in (375,1280):
                page = browser.new_page(viewport={"width":w,"height":920},offline=True)
                errors=[]
                page.on("pageerror", lambda e:errors.append(str(e)))
                page.set_default_timeout(4000)
                page.set_content((LAB/"index.html").read_text(encoding="utf-8"))
                self.assertLessEqual(page.evaluate("document.documentElement.scrollWidth"), w)
                self.assertEqual(page.inner_text("#hits"), "۲")
                self.assertEqual(page.locator("#matrix button").count(),18)
                self.assertEqual(page.inner_text("#clock"),"305.00 ms")
                page.click("#jumpA")
                self.assertIn("تداخل",page.inner_text("#gapA"))
                page.click("#after")
                self.assertNotIn("تداخل",page.inner_text("#gapA"))
                self.assertEqual(page.inner_text("#clock"),"605.00 ms")
                self.assertEqual(page.inner_text("#hits"),"۰")
                page.click("#before")
                page.locator('#matrix button[data-pair="4:5"]').first.click()
                self.assertEqual(page.inner_text("#clock"),"302.05 ms")
                page.select_option("#filter","Violation")
                self.assertEqual(page.locator("#results tr").count(),2)
                page.select_option("#pairs","4")
                self.assertEqual(page.locator("#results tr").count(),1)
                page.click("#play")
                expect(page.locator("#clock")).not_to_have_text("302.05 ms")
                page.click("#play")
                def load(report):
                    page.set_input_files("#file",dict(name="report.json",mimeType="application/json",
                                                     buffer=json.dumps(report).encode()))
                load(clip)
                page.wait_for_selector("#demo", state="hidden")
                self.assertEqual(page.locator("#results tr").count(),2)
                self.assertIn("<b",page.inner_text("#list"))
                self.assertFalse(page.locator("#literal").count())
                load(dict(clip,rows=[]))
                page.wait_for_selector("#problem",state="visible")
                self.assertEqual(page.locator("#results tr").count(),2)
                page.click("#before")
                self.assertTrue(page.is_visible("#demo"))
                self.assertFalse(errors,errors)
                page.close()
            browser.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable",type=Path)
    parser.add_argument("--browser",type=Path)
    args = parser.parse_args()
    CLI, BROWSER = args.executable.resolve(strict=True), args.browser
    unittest.main(argv=[__file__],verbosity=2)
