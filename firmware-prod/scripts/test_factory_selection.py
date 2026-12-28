"""Exercise factory prompts without opening a serial port."""
import unittest
from unittest.mock import patch

import factory


class DeviceSelection(unittest.TestCase):
    rows = [dict(port="COM46", uid="001122334455"),
            dict(port="COM47", uid="aabbccddeeff")]

    def test_select(self):
        for token in ("2", "COM47", " com47 "):
            self.assertEqual(factory.match_device(self.rows, token), (2, self.rows[1]))
        for token in ("", "0", "3", "COM4", "47"):
            self.assertIsNone(factory.match_device(self.rows, token))
        self.assertIsNone(factory.match_device(self.rows * 2, "COM47"))

    def test_refresh_and_cancel(self):
        with patch.object(factory, "devices", side_effect=[[], self.rows, self.rows]), \
             patch("builtins.input", side_effect=["R", "com47", ""]):
            self.assertEqual(factory.choose_device(), (2, self.rows[1]))
            self.assertIsNone(factory.choose_device(verify=True))

    def test_confirmation_is_bound_to_original_device(self):
        board = factory.Board(**self.rows[1])
        with patch.object(factory, "devices", return_value=self.rows[::-1]):
            for token in ("2", "com47", " COM47 ", board.uid):
                with patch("builtins.input", return_value=token):
                    self.assertTrue(factory.confirm_write(board, 2))
            for token in ("", "COM46", "1", "COM4", "BURN"):
                with patch("builtins.input", return_value=token):
                    self.assertFalse(factory.confirm_write(board, 2))
        for changed in ([], [dict(port="COM47", uid=self.rows[0]["uid"])]):
            with patch.object(factory, "devices", return_value=changed), \
                 patch("builtins.input", return_value="2"):
                with self.assertRaises(ValueError):
                    factory.confirm_write(board, 2)


if __name__ == "__main__":
    unittest.main()
