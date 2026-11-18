"""Actual program RPC manager/state projection, offline runtime boundary mocks."""
from pathlib import Path
import os
import shlex
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SANITIZE = "--sanitize" in sys.argv
if SANITIZE:
    sys.argv.remove("--sanitize")


class UiProgram(unittest.TestCase):
    def test_actual_start_binding_control_read_and_cancel(self):
        cjson = Path(os.environ.get("P4_CJSON_SOURCE", ROOT / ".local/esp-idf/components/json/cJSON/cJSON.c"))
        if not cjson.is_file():
            self.skipTest("Local cJSON unavailable; set P4_CJSON_SOURCE")
        with tempfile.TemporaryDirectory(prefix="pipnc-ui-program-") as temporary:
            directory = Path(temporary)
            flags = shlex.split(os.environ.get("CC", "cc")) + ["-std=c11", "-O1" if SANITIZE else "-O2", "-g", "-Wall", "-Wextra", "-Werror"]
            if SANITIZE:
                flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
            obj = directory / "cjson.o"
            dep = subprocess.run(flags + ["-Wno-deprecated-declarations", "-I", str(cjson.parent), "-c", str(cjson), "-o", str(obj)], cwd=ROOT, text=True, capture_output=True)
            self.assertEqual(dep.returncode, 0, dep.stdout + dep.stderr)
            command = flags + ["-Itests/esp32-p4/ui_program_stubs", "-Itests/esp32-p4/stubs", "-I", str(cjson.parent), "-Isrc/firmware/main/compat", "tests/esp32-p4/test_ui_program.c", "src/firmware/main/p4_ui_program.c", "src/firmware/main/p4_ui_state.c", "src/firmware/main/p4_settings.c", str(obj), "-lm", "-pthread", "-o", str(directory / "program")]
            result = subprocess.run(command, cwd=ROOT, text=True, capture_output=True, timeout=60)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(directory / "program")], cwd=ROOT, text=True, capture_output=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            print(result.stdout.strip())


if __name__ == "__main__":
    unittest.main()
