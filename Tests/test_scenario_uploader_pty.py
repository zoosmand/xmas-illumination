#!/usr/bin/env python3
"""End-to-end XMUP CLI test over a real POSIX pseudo-terminal."""

import json
import os
from pathlib import Path
import pty
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import scenario_compiler as compiler  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
UPLOADER = ROOT / "tools" / "scenario_uploader.py"
SIMULATOR = Path(os.environ.get(
    "UPLOAD_DEVICE_SIM", ROOT / "build" / "Tests" / "upload_device_sim"
))


def make_image(red: int, green: int, blue: int) -> bytes:
    source = f"FILL {red} {green} {blue}\nSHOW\nEND\n"
    scenario = compiler.compile_scenario(source, 16)
    return compiler.build_image([scenario], 16)


@unittest.skipUnless(os.name == "posix", "pseudo-terminal test requires POSIX")
class ScenarioUploaderPtyTests(unittest.TestCase):
    def run_cli(self, port: str, *arguments: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [sys.executable, str(UPLOADER), "--port", port, "--timeout", "2",
             *arguments],
            cwd=ROOT,
            text=True,
            capture_output=True,
            timeout=15,
            check=False,
        )

    def test_real_cli_against_real_portable_c_modules(self) -> None:
        self.assertTrue(SIMULATOR.exists(), "make must build upload_device_sim")
        old_image = make_image(255, 0, 0)
        new_image = make_image(0, 255, 0)

        with tempfile.TemporaryDirectory() as directory:
            temporary = Path(directory)
            eeprom_path = temporary / "eeprom.bin"
            read_path = temporary / "read.bin"
            image_path = temporary / "new.bin"
            backup_path = temporary / "backup.bin"
            eeprom_path.write_bytes(old_image)
            image_path.write_bytes(new_image)

            master_fd, slave_fd = pty.openpty()
            slave_name = os.ttyname(slave_fd)
            os.close(slave_fd)
            simulator = subprocess.Popen(
                [str(SIMULATOR), str(master_fd), str(eeprom_path)],
                cwd=ROOT,
                pass_fds=(master_fd,),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )
            try:
                info = self.run_cli(slave_name, "info")
                self.assertEqual(info.returncode, 0, info.stderr)
                self.assertEqual(
                    json.loads(info.stdout),
                    {"flags": 1, "image_size": 512,
                     "max_payload": 520, "version": 1},
                )

                status = self.run_cli(slave_name, "status")
                self.assertEqual(status.returncode, 0, status.stderr)
                self.assertEqual(json.loads(status.stdout)["state"], 0)

                read = self.run_cli(slave_name, "read", str(read_path))
                self.assertEqual(read.returncode, 0, read.stderr)
                self.assertEqual(read_path.read_bytes(), old_image)

                upload = self.run_cli(
                    slave_name, "upload", str(image_path),
                    "--backup", str(backup_path), "--pixels", "16",
                    "--authorize-write",
                )
                self.assertEqual(upload.returncode, 0, upload.stderr)
                self.assertIn("upload verified", upload.stdout)
                self.assertEqual(backup_path.read_bytes(), old_image)
                self.assertEqual(eeprom_path.read_bytes(), new_image)
            finally:
                simulator.terminate()
                try:
                    _, simulator_stderr = simulator.communicate(timeout=5)
                except subprocess.TimeoutExpired:
                    simulator.kill()
                    _, simulator_stderr = simulator.communicate(timeout=5)
                os.close(master_fd)
                self.assertEqual(simulator.returncode, 0, simulator_stderr)


if __name__ == "__main__":
    unittest.main()
