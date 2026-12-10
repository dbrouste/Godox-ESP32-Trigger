"""Execute the current remote command/diagnostic C with mocked SDK and worker.

The DLL is compiled for each run. Set GODOX_HOST_COMPILER to a native Windows
TinyCC executable; absent compiler/platform is an explicit skip. No RF is used.
"""
import ctypes as C
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class RemoteDiagnosticsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if os.name != "nt":
            raise unittest.SkipTest("remote diagnostic DLL requires native Windows TinyCC")
        configured = os.environ.get("GODOX_HOST_COMPILER")
        candidates = [configured] if configured else [
            shutil.which("tcc"),
            ROOT / "artifacts/host-tools/tcc/tcc.exe",
            Path("C:/tools/tcc-cq64/tcc/tcc.exe"),
            Path("C:/tools/tcc/tcc.exe"),
        ]
        compiler = next((Path(path) for path in candidates if path and Path(path).is_file()), None)
        if not compiler:
            raise unittest.SkipTest("native Windows TinyCC missing; set GODOX_HOST_COMPILER")
        cls.temp = tempfile.TemporaryDirectory(prefix="godox-remote-diagnostics-")
        cls.addClassCleanup(cls.temp.cleanup)
        dll_path = Path(cls.temp.name) / "remote_diagnostics.dll"
        command = [str(compiler), "-shared", "-rdynamic", "-DCONFIG_IDF_TARGET_ESP32C3=1"]
        for folder in ["tests/host/remote_include", "components/remote_ctrl/include",
                       "components/stage_control/include", "components/rf_transmitter/include"]:
            command.extend(["-I", str(ROOT / folder)])
        command.extend([str(ROOT / "components/remote_ctrl/remote_cmd.c"),
                        str(ROOT / "tests/host/mock_remote.c"), "-o", str(dll_path)])
        built = subprocess.run(command, capture_output=True, text=True, timeout=30)
        if built.returncode:
            raise AssertionError("remote diagnostic C compilation failed:\n" + built.stdout + built.stderr)
        cls.lib = C.CDLL(str(dll_path))
        cls.addClassCleanup(cls.unload_library)
        cls.lib.remote_ctrl_status_json.argtypes = [C.c_void_p, C.c_size_t]
        cls.lib.remote_ctrl_status_json.restype = C.c_int
        cls.lib.remote_ctrl_exec.argtypes = [C.c_char_p, C.c_void_p, C.c_size_t]
        cls.lib.remote_ctrl_exec.restype = C.c_int
        cls.lib.remote_ctrl_reset_reason.restype = C.c_char_p
        cls.lib.mock_remote_uptime.argtypes = [C.c_int64]
        for name in ["mock_remote_task_error", "mock_remote_command_result",
                     "mock_remote_reset_reason", "mock_remote_fault"]:
            getattr(cls.lib, name).argtypes = [C.c_int]
        cls.lib.mock_remote_arm_calls.restype = C.c_uint

    @classmethod
    def unload_library(cls):
        release = C.WinDLL("kernel32", use_last_error=True).FreeLibrary
        release.argtypes = [C.c_void_p]
        release.restype = C.c_int
        if not release(cls.lib._handle):
            raise OSError(C.get_last_error(), "FreeLibrary remote diagnostic DLL failed")
        cls.lib = None

    def setUp(self):
        self.lib.mock_remote_reset()
        self.assertEqual(self.execute("arm"), (0, "OK"))  # Clear the C module's last error.
        self.lib.mock_remote_reset()

    def execute(self, command):
        reply = C.create_string_buffer(64)
        encoded = command.encode() if command is not None else None
        result = self.lib.remote_ctrl_exec(encoded, reply, len(reply))
        return result, reply.value.decode()

    def status(self):
        guarded = (C.c_ubyte * 514)(*[0xa5] * 514)
        written = self.lib.remote_ctrl_status_json(C.byref(guarded, 1), 512)
        self.assertEqual((guarded[0], guarded[-1]), (0xa5, 0xa5))
        data = bytes(guarded[1:513]).split(b"\0", 1)[0]
        self.assertEqual(written, len(data))
        self.assertLess(written, 511, "512-byte diagnostic JSON was truncated")
        return json.loads(data)

    def test_maximum_snapshot_is_complete_valid_json_in_512_bytes(self):
        self.lib.mock_remote_maximum()
        self.lib.mock_remote_command_result(0x108)
        self.assertEqual(self.execute("arm"), (0x108, "ERR:ESP_ERR_INVALID_RESPONSE"))
        state = self.status()
        self.assertEqual((state["ch"], state["id"], state["pwr"], state["cnt"], state["intv"]),
                         (32, 99, 7, 999, 60000))
        self.assertEqual((state["sc"], state["sent"], state["shot_us"], state["nt"]),
                         (2**32 - 1, 65535, 2**32 - 1, 32))
        self.assertEqual(len(state["ver"]), 31)
        self.assertEqual((state["diag"], state["reset"], state["fault"]), (1, "power_glitch", 1))
        self.assertEqual((state["err"], state["cmd_err"]),
                         ("ESP_ERR_INVALID_RESPONSE", "ESP_ERR_INVALID_RESPONSE"))
        self.assertEqual(state["up"], (2**63 - 1) // 1000)

    def test_reset_reasons_and_unknown_are_mapped_by_real_c(self):
        names = ["unknown", "power_on", "external", "software", "panic", "int_wdt",
                 "task_wdt", "watchdog", "deep_sleep", "brownout", "sdio", "usb",
                 "jtag", "efuse", "power_glitch", "cpu_lockup"]
        for reason, expected in list(enumerate(names)) + [(99, "unknown")]:
            with self.subTest(reason=reason):
                self.lib.mock_remote_reset_reason(reason)
                self.assertEqual(self.lib.remote_ctrl_reset_reason().decode(), expected)
                self.assertEqual(self.status()["reset"], expected)

    def test_uptime_preserves_64_bit_milliseconds(self):
        for microseconds in [0, 999, 1000, (2**32 + 123) * 1000 + 999, 2**63 - 1]:
            with self.subTest(microseconds=microseconds):
                self.lib.mock_remote_uptime(microseconds)
                self.assertEqual(self.status()["up"], microseconds // 1000)

    def test_task_failure_and_immediate_command_failure_are_independent(self):
        self.lib.mock_remote_task_error(0x107)
        self.lib.mock_remote_command_result(0x103)
        self.assertEqual(self.execute("arm"), (0x103, "ERR:ESP_ERR_INVALID_STATE"))
        state = self.status()
        self.assertEqual((state["err"], state["cmd_err"]), ("ESP_ERR_TIMEOUT", "ESP_ERR_INVALID_STATE"))
        self.lib.mock_remote_command_result(0)
        self.assertEqual(self.execute("arm"), (0, "OK"))
        self.assertEqual(self.lib.mock_remote_arm_calls(), 2)
        state = self.status()
        self.assertEqual((state["err"], state["cmd_err"], state["armed"]), ("ESP_ERR_TIMEOUT", "ESP_OK", 0))
        self.lib.mock_remote_task_error(0)
        self.assertEqual(self.status()["err"], "ESP_OK")

    def test_invalid_commands_change_command_error_without_dispatching_arm(self):
        self.lib.mock_remote_task_error(-1)
        for command in [None, "", " \t\r\n", "missing-command", "set ch 33"]:
            with self.subTest(command=command):
                self.assertEqual(self.execute(command), (0x102, "ERR:ESP_ERR_INVALID_ARG"))
                self.assertEqual(self.lib.mock_remote_arm_calls(), 0)
                state = self.status()
                self.assertEqual((state["err"], state["cmd_err"]), ("ESP_FAIL", "ESP_ERR_INVALID_ARG"))
        self.assertEqual(self.execute("arm"), (0, "OK"))
        self.assertEqual(self.lib.mock_remote_arm_calls(), 1)
        self.assertEqual(self.status()["cmd_err"], "ESP_OK")

    def test_rf_fault_is_reported_separately_from_both_error_fields(self):
        for fault in [1, 0]:
            self.lib.mock_remote_fault(fault)
            state = self.status()
            self.assertEqual((state["fault"], state["err"], state["cmd_err"]), (fault, "ESP_OK", "ESP_OK"))


if __name__ == "__main__":
    unittest.main()
