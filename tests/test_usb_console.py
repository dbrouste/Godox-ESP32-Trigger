"""Execute the USB-aware linenoise wrapper with a simulated USB host.

The actual main/usb_console.c is compiled for each run. SDK mocks only record
connection state, scheduler delays, and the original linenoise return value.
"""
import ctypes as C
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class UsbConsoleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if os.name != "nt":
            raise unittest.SkipTest("USB console DLL requires native Windows TinyCC")
        configured = os.environ.get("GODOX_HOST_COMPILER")
        candidates = [configured] if configured else [
            shutil.which("tcc"), ROOT / "artifacts/host-tools/tcc/tcc.exe",
            Path("C:/tools/tcc-cq64/tcc/tcc.exe"), Path("C:/tools/tcc/tcc.exe"),
        ]
        compiler = next((Path(path) for path in candidates if path and Path(path).is_file()), None)
        if not compiler:
            raise unittest.SkipTest("native Windows TinyCC missing; set GODOX_HOST_COMPILER")
        cls.temp = tempfile.TemporaryDirectory(prefix="godox-usb-console-")
        cls.addClassCleanup(cls.temp.cleanup)
        dll = Path(cls.temp.name) / "usb_console.dll"
        command = [str(compiler), "-shared", "-rdynamic",
                   "-I", str(ROOT / "tests/host/usb_console_include"),
                   "-I", str(ROOT / "main"),
                   str(ROOT / "main/usb_console.c"),
                   str(ROOT / "tests/host/mock_usb_console.c"), "-o", str(dll)]
        built = subprocess.run(command, capture_output=True, text=True, timeout=30)
        if built.returncode:
            raise AssertionError("USB console C compilation failed:\n" + built.stdout + built.stderr)
        cls.lib = C.CDLL(str(dll))
        cls.addClassCleanup(cls.unload_library)
        cls.wrapper = getattr(cls.lib, "__wrap_linenoise")
        cls.wrapper.argtypes = [C.c_void_p]
        cls.wrapper.restype = C.c_void_p
        cls.lib.mock_usb_console_connections.argtypes = [C.POINTER(C.c_ubyte), C.c_size_t]
        cls.lib.mock_usb_console_null_line.argtypes = [C.c_int]
        cls.lib.mock_usb_console_delay.argtypes = [C.c_uint]
        cls.lib.mock_usb_console_delay.restype = C.c_uint32
        cls.lib.mock_usb_console_prompt.restype = C.c_void_p
        cls.lib.mock_usb_console_line.restype = C.c_void_p
        for name in ["real_calls", "unsafe_calls", "connection_checks", "delay_count"]:
            getattr(cls.lib, "mock_usb_console_" + name).restype = C.c_uint

    @classmethod
    def unload_library(cls):
        release = C.WinDLL("kernel32", use_last_error=True).FreeLibrary
        release.argtypes = [C.c_void_p]
        release.restype = C.c_int
        if not release(cls.lib._handle):
            raise OSError(C.get_last_error(), "FreeLibrary USB console DLL failed")
        cls.lib = None

    def setUp(self):
        self.lib.mock_usb_console_reset()
        self.prompt = C.create_string_buffer(b"godox> ")

    def connections(self, *steps):
        sequence = (C.c_ubyte * len(steps))(*steps)
        self.lib.mock_usb_console_connections(sequence, len(sequence))

    def delays(self):
        return [self.lib.mock_usb_console_delay(index)
                for index in range(self.lib.mock_usb_console_delay_count())]

    def test_no_host_yields_until_connected_then_returns_original_line(self):
        self.connections(0, 0, 0, 1)
        line = self.wrapper(self.prompt)
        self.assertEqual(self.delays(), [100, 100, 100])
        self.assertEqual(self.lib.mock_usb_console_connection_checks(), 4)
        self.assertEqual(self.lib.mock_usb_console_real_calls(), 1)
        self.assertEqual(self.lib.mock_usb_console_unsafe_calls(), 0)
        self.assertEqual(line, self.lib.mock_usb_console_line())
        self.assertEqual(C.string_at(line), b"status")

    def test_connected_host_preserves_prompt_and_line_pointers_without_delay(self):
        line = self.wrapper(self.prompt)
        self.assertEqual(self.lib.mock_usb_console_prompt(), C.addressof(self.prompt))
        self.assertEqual(line, self.lib.mock_usb_console_line())
        self.assertEqual(self.lib.mock_usb_console_real_calls(), 1)
        self.assertEqual(self.delays(), [])

    def test_null_result_yields_before_repl_can_retry(self):
        self.lib.mock_usb_console_null_line(1)
        self.assertIsNone(self.wrapper(self.prompt))
        self.assertEqual(self.delays(), [10])
        self.assertEqual(self.lib.mock_usb_console_real_calls(), 1)
        self.lib.mock_usb_console_null_line(0)
        self.assertEqual(self.wrapper(self.prompt), self.lib.mock_usb_console_line())
        self.assertEqual(self.delays(), [10])

    def test_disconnect_reconnect_waits_without_calling_original_while_offline(self):
        self.connections(1, 0, 0, 1)
        self.assertEqual(self.wrapper(self.prompt), self.lib.mock_usb_console_line())
        self.assertEqual(self.delays(), [])
        self.assertEqual(self.wrapper(self.prompt), self.lib.mock_usb_console_line())
        self.assertEqual(self.delays(), [100, 100])
        self.assertEqual(self.lib.mock_usb_console_real_calls(), 2)
        self.assertEqual(self.lib.mock_usb_console_unsafe_calls(), 0)

    def test_repeated_null_returns_cannot_form_a_busy_loop(self):
        self.lib.mock_usb_console_null_line(1)
        for _ in range(8):
            self.assertIsNone(self.wrapper(self.prompt))
        self.assertEqual(self.lib.mock_usb_console_real_calls(), 8)
        self.assertEqual(self.delays(), [10] * 8)


if __name__ == "__main__":
    unittest.main()
