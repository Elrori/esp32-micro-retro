"""Run with python tools/test_usb_pad.py. No hardware is accessed."""
import csv
import tempfile
import tkinter as tk
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

import usb_pad


class PadTest(unittest.TestCase):
    def test_packet(self):
        self.assertEqual(usb_pad.packet(0), b"\xfe\x00\x00\x55")
        for mask in range(1 << 14):
            sync, lo, hi, check = usb_pad.packet(mask)
            self.assertEqual(sync, 254)
            self.assertLess(max(lo, hi, check), 128)
            self.assertEqual(lo | hi << 7, mask)
            self.assertEqual(check, lo ^ hi ^ 0x55)

    @patch("usb_pad.list_ports.comports", return_value=[])
    @patch("usb_pad.serial.Serial")
    def test_session(self, serial, ports):
        root = tk.Tk()
        root.withdraw()
        self.addCleanup(root.destroy)
        pad = usb_pad.Pad(root)
        pad.port.set("MOCK")
        pad.toggle()
        link = serial.return_value
        link.write.return_value = 4
        link.read.side_effect = [
            b"FPS:50\r\nMICRO_RETRO USB_PAD connected\nMICRO_RETRO emu_fps=59.",
            b"72 submitted_fps=55.20 dropped=23 internal_free=999\r\n",
            OSError("unplugged"),
        ]
        pad.tick()
        self.assertFalse(pad.samples)
        for name in ("Up", "x", "s"):
            pad.key(SimpleNamespace(keysym=name), True)
        link.write.assert_called_with(usb_pad.packet(0x2101))
        pad.key(SimpleNamespace(keysym="x"), False)
        link.write.assert_called_with(usb_pad.packet(0x2001))
        pad.release()
        link.write.assert_called_with(usb_pad.packet(0))
        pad.tick()
        self.assertEqual(pad.samples[0][1:4], ("59.72", "55.20", "23"))
        self.assertEqual(pad.samples[0][4:], ("",) * 5)
        pad.line("MICRO_RETRO emu_fps=59.73 submitted_fps=59.73 dropped=0 internal_free=123 "
                 "psram_free=456 audio=pdm submit_us=23.1 underruns=2 discarded=3 dma_blocks=640")
        self.assertEqual(pad.samples[1][4:], ("pdm", "23.1", "2", "3", "640"))
        self.assertIn("PDM", pad.audio.cget("text"))
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "test.csv"
            with patch("usb_pad.filedialog.asksaveasfilename", return_value=path):
                pad.export()
            with path.open(encoding="utf-8-sig") as f:
                rows = list(csv.reader(f))
                self.assertEqual(rows[0], list(usb_pad.CSV_FIELDS))
                self.assertEqual(rows[1:], [list(row) for row in pad.samples])
        pad.tick()
        self.assertIsNone(pad.link)
        self.assertEqual(pad.target, "MOCK")
        link.read.side_effect = [b""]
        pad.retry = 0
        pad.tick()
        self.assertEqual(link.open.call_count, 2)
        self.assertEqual(pad.mask, 0)
        pad.toggle()


if __name__ == "__main__":
    unittest.main()
