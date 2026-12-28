"""Offline trajectory report tests. Pass an optional zerix-agent path for the real CAD trace."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[1]
AI = ROOT / "services" / "ai"
sys.path.insert(0, str(AI))
sys.dont_write_bytecode = True
import trajectory as report
from zerix_ai import Zerix, ZerixError

AGENT = None


def example(pair=True):
    rows = [{"time": i, "originMm": [i, -i, 1], "pathMm": i*2**.5} for i in range(3)]
    result = {"id": 10, "samples": 3, "seconds": 2, "rows": rows, "sampledLengthMm": rows[-1]["pathMm"]}
    if pair:
        result.update(other=5, contacts=1, interferences=1, minGapMm=0, maxOverlapMm3=4)
        for row, state, gap, volume in zip(rows, ["Clearance", "Contact", "Interference"], [3,0,0], [0,0,4]):
            row.update(state=state, gapMm=gap, overlapMm3=volume)
    return result


class Trajectory(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Zerix مسیر ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.client = Mock()

    def test_pair_and_escaping(self):
        source = 'gear</script><img src=x>.zasm'
        clip = '"><script>alert(1)</script>.zmotion'
        self.client.call.return_value = example()
        summary = report.trajectory(self.client, self.root, source, 10, 3, 5, clip)
        self.client.call.assert_called_once_with("zerix_trace", {
            "input": source, "id": 10, "samples": 3, "other": 5, "clip": clip})
        self.assertTrue(summary["sampledOnly"])
        self.assertEqual(summary["interferences"], 1)
        path = Path(summary["html"])
        self.assertEqual(list(self.root.iterdir()), [path])
        page = path.read_text(encoding="utf-8")
        self.assertEqual(page.count("<script>"), 1)
        self.assertIn("&lt;script&gt;alert(1)&lt;/script&gt;", page)
        self.assertNotIn("<img", page)
        self.assertNotIn("innerHTML", page)
        self.assertIn("script-src 'sha256-", page)
        self.assertIn("برخورد بین دو نمونه", page)
        self.assertIn('max="2"', page)
        self.assertEqual(page.count('class="marker"'), 4)
        self.assertIn('data-index="2">بیشترین تداخل', page)
        self.assertIn("<td>تماس</td>", page)
        self.assertIn("<td>تداخل</td>", page)

    def test_stationary_and_no_overwrite(self):
        data = example(False)
        data["sampledLengthMm"] = 0
        for row in data["rows"]:
            row.update(originMm=[0,0,0], pathMm=0)
        self.client.call.return_value = data
        with patch.object(report.uuid, "uuid4", return_value=Mock(hex="fixed")):
            result = report.trajectory(self.client, self.root, "base.zasm", 10, 3)
            self.client.call.assert_called_once_with("zerix_trace", {"input": "base.zasm", "id": 10, "samples": 3})
            path = Path(result["html"])
            page = path.read_text(encoding="utf-8")
            self.assertEqual(page.count('class="marker"'), 2)
            self.assertNotIn("حجم تداخل", page)
            before = path.read_bytes()
            with self.assertRaises(FileExistsError):
                report.trajectory(self.client, self.root, "base.zasm", 10, 3)
            self.assertEqual(path.read_bytes(), before)

    def test_invalid_args_and_measurements(self):
        for part, count, other in [(0,3,1), (10,1,5), (10,122,5), (10,3,10), (10,3,97)]:
            with self.assertRaises(ValueError):
                report.trajectory(self.client, self.root, "base.zasm", part, count, other)
        self.client.call.assert_not_called()
        for change in ({"state":"<svg>"}, {"time":0}, {"originMm":[0,1]}, {"pathMm":float("inf")},
                       {"gapMm":-1}, {"overlapMm3":float("nan")}):
            self.client.call.return_value = data = example()
            data["rows"][1].update(change)
            with self.assertRaises(ZerixError):
                report.trajectory(self.client, self.root, "base.zasm", 10, 3, 5)
        self.assertFalse(list(self.root.iterdir()))

    def test_agent(self):
        if not AGENT:
            self.skipTest("Pass a zerix-agent path for integration testing.")
        model = self.root / "stage.zasm"
        model.write_bytes((ROOT / "examples" / model.name).read_bytes())
        clip = self.root / "cycle.zmotion"
        Zerix(self.root, agent=AGENT).call("zerix_keyframes", {
            "input":model.name, "output":clip.name, "seconds":6})
        before = {p: p.read_bytes() for p in (model, clip)}
        command = [sys.executable, "-B", str(AI / "trajectory.py"), str(self.root),
                   "--agent", str(AGENT), "--input", model.name, "--id", "10"]
        default = json.loads(subprocess.check_output([*command, "--samples", "2"], timeout=180))
        self.assertEqual(default["seconds"], 4)
        self.assertNotIn("minGapMm", default)
        result = json.loads(subprocess.check_output(
            [*command, "--clip", clip.name, "--samples", "5", "--other", "5"], timeout=180))
        self.assertEqual(result["seconds"], 6)
        self.assertAlmostEqual(result["minGapMm"], 13, places=5)
        self.assertGreater(result["sampledLengthMm"], 300)
        self.assertEqual(result["clipSha256"], hashlib.sha256(before[clip]).hexdigest())
        self.assertEqual(result["inputSha256"], hashlib.sha256(before[model]).hexdigest())
        self.assertEqual({p: p.read_bytes() for p in before}, before)
        self.assertEqual(set(self.root.iterdir()), {*before, Path(default["html"]), Path(result["html"])})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("agent", type=Path, nargs="?")
    args, rest = parser.parse_known_args()
    AGENT = args.agent
    unittest.main(argv=[sys.argv[0], *rest])
