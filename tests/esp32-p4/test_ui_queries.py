"""Actual CPU0 GUI RPCs with real compiler/SD modules and mocked runtime.

Offline only. python3 tests/esp32-p4/test_ui_queries.py [-v] [--sanitize]
P4_CJSON_SOURCE and OPENSSL_PREFIX optionally select local dependencies.
"""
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


class UiQueries(unittest.TestCase):
    def test_actual_rpc_guards_persistence_and_pure_compiler(self):
        cjson = Path(os.environ.get("P4_CJSON_SOURCE", ROOT / ".local/esp-idf/components/json/cJSON/cJSON.c"))
        if not cjson.is_file():
            self.skipTest("Local cJSON source unavailable; set P4_CJSON_SOURCE")
        ssl = Path(os.environ.get("OPENSSL_PREFIX", "/opt/homebrew/opt/openssl@3"))
        if not ssl.is_dir():
            ssl = Path(subprocess.check_output(["pkg-config", "--variable=prefix", "openssl"], text=True).strip())
        with tempfile.TemporaryDirectory(prefix="pipnc-query-build-") as temp:
            directory = Path(temp)
            flags = shlex.split(os.environ.get("CC", "cc")) + ["-std=c11", "-O1" if SANITIZE else "-O2", "-g", "-Wall", "-Wextra", "-Werror"]
            if SANITIZE:
                flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
            dependency = directory / "cjson.o"
            subprocess.run(flags + ["-Wno-deprecated-declarations", "-I", str(cjson.parent), "-c", str(cjson), "-o", str(dependency)], cwd=ROOT, check=True, capture_output=True, text=True)
            sources = ["tests/esp32-p4/test_ui_queries.c"] + ["src/firmware/main/" + name + ".c" for name in ("p4_ui_queries", "p4_files", "p4_settings", "p4_config", "p4_control", "p4_program", "p4_stream")] + ["src/backend/programs.c"]
            command = flags + ["-I", str(ssl / "include"), "-I", str(cjson.parent), "-I", "src/firmware/main/compat"] + sources + [str(dependency), "-L", str(ssl / "lib"), "-lcrypto", "-lm", "-o", str(directory / "queries")]
            compiled = subprocess.run(command, cwd=ROOT, text=True, capture_output=True, timeout=120)
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            result = subprocess.run([str(directory / "queries")], cwd=ROOT, text=True, capture_output=True, timeout=60)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            print(result.stdout.strip())


if __name__ == "__main__":
    unittest.main()
