"""No device access or key programming."""
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch
import factory_batch as batch

def simulate(number, row, manifest, folder, fingerprint):
    return "FAILED" if number == 4 else "PASS"


class BatchTest(unittest.TestCase):
    rows = [dict(port=f"COM{i}", uid=f"{i:012x}") for i in range(1,21)]

    def test_two_groups(self):
        with TemporaryDirectory() as tmp:
            targets = batch.select(self.rows, "BURN ALL")
            self.assertEqual(batch.run(targets, {"build":"test"}, Path(tmp), b"", simulate), 1)
            report = (Path(tmp)/"summary.txt").read_text(encoding="utf-8")
            self.assertEqual(report.count("PASS"),19)
            self.assertIn("COM4 000000000004 FAILED",report)

    def test_selection(self):
        self.assertEqual(len(batch.select(self.rows,"BURN ALL")),20)
        self.assertEqual(batch.select(self.rows,"BURN 1,com20"),[(1,self.rows[0]),(20,self.rows[-1])])
        for choice in ("", "ALL", "BURN 1,COM1", "BURN 21", "BURN 1,", "UPDATE ALL"):
            with self.assertRaises(ValueError):
                batch.select(self.rows,choice)
        with self.assertRaises(ValueError):
            batch.select(self.rows+self.rows,"BURN ALL")

    def test_identity(self):
        board=batch.Board(**self.rows[0])
        with patch("factory.devices",return_value=self.rows[::-1]):
            batch.check_identity(board)
        for rows in ([],self.rows[1:],self.rows*2,[dict(port="COM1",uid=self.rows[-1]["uid"])]):
            with patch("factory.devices",return_value=rows), self.assertRaises(ValueError):
                batch.check_identity(board)


if __name__=="__main__":
    unittest.main()
