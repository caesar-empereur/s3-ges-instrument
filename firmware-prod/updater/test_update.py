"""Offline customer and factory tests. Never open a serial port."""
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch
import zlib
from firmware import Release, SIZE
from device import Board, regions, SECTOR
import update


class Flash:
    def __init__(self, factory):
        self.secure_download_mode = not factory
        self.IS_STUB = False
        self.FLASH_WRITE_SIZE = 1024
        self._port = SimpleNamespace(timeout=3, is_open=True)
        self.data = bytearray(SIZE)  # simulate a fully used device
        self.sent = self.packets = 0
        self.written = []

    def run_stub(self):
        assert not self.secure_download_mode
        self.IS_STUB = True
        self.FLASH_WRITE_SIZE = 16384
        return self

    def flash_set_parameters(self, size):
        assert self.IS_STUB and size == SIZE

    def erase(self, start, length):
        assert start % SECTOR == length % SECTOR == 0
        assert 0 <= start < start+length <= SIZE
        self.data[start:start+length] = b"\xff"*length

    def erase_region(self, start, length):
        assert self.IS_STUB
        self.erase(start, length)

    def flash_begin(self, length, start, logging):
        assert not self.IS_STUB
        self.erase(start, length)
        self.start = start
        self.length = length

    def flash_block(self, block, seq, timeout):
        assert timeout == self._port.timeout
        assert not self.IS_STUB and len(block) == 1024
        if seq == 0:
            self.written.append(self.start)
        offset = seq*1024
        assert offset+1024 <= self.length
        self.data[self.start+offset:self.start+offset+1024] = block
        self.sent += len(block)
        self.packets += 1

    def flash_defl_begin(self, length, packed, start):
        assert self.IS_STUB
        self.erase(start, length)
        self.start, self.length, self.packed = start, length, packed
        self.written.append(start)
        self.buffer = bytearray()

    def flash_defl_block(self, block, seq, timeout):
        assert timeout == self._port.timeout and self.IS_STUB
        assert len(self.buffer) == seq*self.FLASH_WRITE_SIZE
        self.buffer.extend(block)
        self.sent += len(block)
        self.packets += 1

    def flash_defl_finish(self, reboot, timeout):
        assert not reboot and len(self.buffer) == self.packed
        data = zlib.decompress(self.buffer)
        assert len(data) == self.length
        self.data[self.start:self.start+self.length] = data


class Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.release = Release.load()

    def test_invalid_packages(self):
        with self.assertRaises(ValueError):
            Release.verify(self.release.image[:-1])
        bad = bytearray(self.release.image)
        for pos in (0, 0x10000, 0x11000, 0x20000, 0xba0000, SIZE-1):
            bad[pos] ^= 1
            with self.assertRaises(ValueError):
                Release.verify(bytes(bad))
            bad[pos] ^= 1

    def test_fast_paths(self):
        image = self.release.image
        occupied = [a for a,b,empty in regions(image) if not empty]
        for factory in (False,True):
            board = Board("test","COM0")
            flash = board.esp = Flash(factory)
            progress = []
            board.write(image,progress.append,factory=factory)
            self.assertEqual(flash.data, image)
            self.assertEqual(flash._port.timeout, 3)
            self.assertEqual(flash.written,occupied[1:]+occupied[:1])
            self.assertEqual(progress[-1],1)
            self.assertEqual(progress,sorted(progress))
            self.assertLess(flash.sent,SIZE)
            print("factory" if factory else "customer",flash.sent,"bytes",flash.packets,"packets")

    def test_interrupt(self):
        board = Board("test","COM0")
        esp = board.esp = Flash(False)
        esp.flash_block = Mock(side_effect=OSError)
        with self.assertRaises(OSError):
            board.write(self.release.image,Mock())
        self.assertEqual(esp._port.timeout,3)

    def test_cancel(self):
        with patch("update.devices",return_value=[dict(uid="abcd",port="COM47")]), \
             patch("update.Board") as board, patch("sys.argv",["update"]), \
             patch("builtins.input",side_effect=["COM47","n"]):
            update.main()
            board.assert_not_called()

    @patch("device.devices", return_value=[dict(uid="test", port="COM0")])
    @patch("esptool.detect_chip")
    def test_wrong_board(self, detect, _):
        esp = detect.return_value
        esp.CHIP_NAME="ESP32-S3"
        esp.IS_STUB=False
        esp.get_security_info.return_value = dict(parsed_flags={"SECURE_BOOT_EN":False},
                                                  flash_crypt_cnt=0,key_purposes=[0])
        with self.assertRaises(ValueError):
            Board("test","COM0").connect()
        esp.flash_begin.assert_not_called()


if __name__ == "__main__":
    unittest.main()
