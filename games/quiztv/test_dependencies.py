import io
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

from dependencies import overlap, report, union
from timing import park_signals


class Timeline(unittest.TestCase):
    def test_overlap(self):
        self.assertEqual(overlap(union([(3, 6), (0, 5)]), [(1, 2), (4, 9)]), 3)
        self.assertEqual(overlap([], [(0, 8)]), 0)

    def test_signals(self):
        log = """[tv-clock] dt=1000 frames=10
[tv-dma] park_signals=100
[tv-clock] dt=1000 frames=20
[tv-dma] park_signals=40
[tv-clock] dt=1000 frames=30
"""
        self.assertEqual(park_signals(log, 0.1, 3), 2)
        self.assertIsNone(park_signals(log, 2, 3))

    def test_gaps(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "trace"
            path.write_text("""# spans=10 dropped=0
8 0 0 0 0 0
7 0 0 0 0 100
103 0 a a 99 99
101 7 b 0 400 400
7 0 0 0 500 600
103 2 b c 599 599
16 4 22 0 550 910
7 0 0 0 900 1000
103 0 c c 990 990
8 0 0 0 1000 1000
""")
            output = io.StringIO()
            with redirect_stdout(output):
                report(path)
            text = " ".join(output.getvalue().split())
            self.assertIn("empty 0.300", text)
            self.assertIn("after PUT 0.100", text)
            self.assertIn("park 0.300", text)
            self.assertIn("job 34 0.360 0.300", text)
            path.write_text("# spans=10 dropped=1\n")
            with self.assertRaises(ValueError):
                report(path)


if __name__ == "__main__":
    unittest.main()
