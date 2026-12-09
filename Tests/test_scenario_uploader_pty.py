#!/usr/bin/env python3
"""End-to-end XMUP CLI test over a real POSIX pseudo-terminal."""

from contextlib import contextmanager
import json
import os
from pathlib import Path
import pty
import subprocess
import sys
import tempfile
import time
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


@contextmanager
def simulator_session(eeprom_path: Path,
                      faults: dict[str, str] | None = None):
    master_fd, slave_fd = pty.openpty()
    slave_name = os.ttyname(slave_fd)
    os.close(slave_fd)
    environment = os.environ.copy()
    if faults:
        environment.update(faults)
    simulator = subprocess.Popen(
        [str(SIMULATOR), str(master_fd), str(eeprom_path)],
        cwd=ROOT,
        pass_fds=(master_fd,),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        env=environment,
    )
    try:
        yield slave_name
    finally:
        simulator.terminate()
        try:
            _, simulator_stderr = simulator.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            simulator.kill()
            _, simulator_stderr = simulator.communicate(timeout=5)
        os.close(master_fd)
        if simulator.returncode != 0:
            raise AssertionError(simulator_stderr)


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

            with simulator_session(eeprom_path) as slave_name:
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

    def test_direct_backup_failure_cleanup_and_retry(self) -> None:
        old_image = make_image(255, 0, 0)
        new_image = make_image(0, 255, 0)
        with tempfile.TemporaryDirectory() as directory:
            temporary = Path(directory)
            eeprom = temporary / "eeprom.bin"
            image = temporary / "new.bin"
            eeprom.write_bytes(old_image)
            image.write_bytes(new_image)
            with simulator_session(
                eeprom, {"UPLOAD_SIM_FAIL_BACKUP_READS": "3",
                         "UPLOAD_SIM_EAGER_STAGE": "1"}
            ) as port:
                failed = self.run_cli(
                    port, "upload", str(image), "--backup",
                    str(temporary / "failed-backup.bin"), "--pixels", "16",
                    "--authorize-write",
                )
                self.assertNotEqual(failed.returncode, 0)
                self.assertIn("device rejected request", failed.stderr)
                self.assertIn("storage failure", failed.stderr)
                self.assertFalse((temporary / "failed-backup.bin").exists())
                status = self.run_cli(port, "status")
                self.assertEqual(json.loads(status.stdout)["state"], 0)
                retry = self.run_cli(
                    port, "upload", str(image), "--backup",
                    str(temporary / "retry-backup.bin"), "--pixels", "16",
                    "--authorize-write",
                )
                self.assertEqual(retry.returncode, 0, retry.stderr)
                self.assertEqual((temporary / "retry-backup.bin").read_bytes(),
                                 old_image)
                self.assertEqual(eeprom.read_bytes(), new_image)

    def test_polled_backup_failure_cleanup_and_retry(self) -> None:
        old_image = make_image(255, 0, 0)
        new_image = make_image(0, 255, 0)
        with tempfile.TemporaryDirectory() as directory:
            temporary = Path(directory)
            eeprom = temporary / "eeprom.bin"
            image = temporary / "new.bin"
            eeprom.write_bytes(old_image)
            image.write_bytes(new_image)
            with simulator_session(
                eeprom, {"UPLOAD_SIM_FAIL_BACKUP_READS": "3",
                         "UPLOAD_SIM_READ_DELAY_US": "120000"}
            ) as port:
                failed = self.run_cli(
                    port, "upload", str(image), "--backup",
                    str(temporary / "failed-backup.bin"), "--pixels", "16",
                    "--authorize-write",
                )
                self.assertNotEqual(failed.returncode, 0)
                self.assertIn("stage failed", failed.stderr)
                self.assertIn("storage failure", failed.stderr)
                self.assertFalse((temporary / "failed-backup.bin").exists())
                status = self.run_cli(port, "status")
                self.assertEqual(json.loads(status.stdout)["state"], 0)
                retry = self.run_cli(
                    port, "upload", str(image), "--backup",
                    str(temporary / "retry-backup.bin"), "--pixels", "16",
                    "--authorize-write",
                )
                self.assertEqual(retry.returncode, 0, retry.stderr)
                self.assertEqual((temporary / "retry-backup.bin").read_bytes(),
                                 old_image)
                self.assertEqual(eeprom.read_bytes(), new_image)

    def test_dropped_backup_recovers_before_long_timeout(self) -> None:
        old_image = make_image(255, 0, 0)
        new_image = make_image(0, 255, 0)
        with tempfile.TemporaryDirectory() as directory:
            temporary = Path(directory)
            eeprom = temporary / "eeprom.bin"
            image = temporary / "new.bin"
            backup = temporary / "backup.bin"
            eeprom.write_bytes(old_image)
            image.write_bytes(new_image)
            with simulator_session(
                eeprom, {"UPLOAD_SIM_DROP_BACKUP": "1"}
            ) as port:
                started = time.monotonic()
                result = self.run_cli(
                    port, "upload", str(image), "--backup", str(backup),
                    "--pixels", "16", "--authorize-write",
                )
                elapsed = time.monotonic() - started
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertLess(elapsed, 5.0)
                self.assertEqual(backup.read_bytes(), old_image)
                self.assertEqual(eeprom.read_bytes(), new_image)

    def test_dropped_confirmation_ack_is_not_retransmitted(self) -> None:
        old_image = make_image(255, 0, 0)
        new_image = make_image(0, 255, 0)
        with tempfile.TemporaryDirectory() as directory:
            temporary = Path(directory)
            eeprom = temporary / "eeprom.bin"
            image = temporary / "new.bin"
            backup = temporary / "backup.bin"
            stats = temporary / "stats.txt"
            eeprom.write_bytes(old_image)
            image.write_bytes(new_image)
            with simulator_session(
                eeprom, {"UPLOAD_SIM_DROP_ACK": "1",
                         "UPLOAD_SIM_STATS": str(stats)}
            ) as port:
                result = self.run_cli(
                    port, "upload", str(image), "--backup", str(backup),
                    "--pixels", "16", "--authorize-write",
                )
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(stats.read_text(), "confirmations=1\n")
                self.assertEqual(eeprom.read_bytes(), new_image)

    def test_crc_invalid_false_frame_wrapping_real_responses(self) -> None:
        old_image = make_image(255, 0, 0)
        new_image = make_image(0, 255, 0)
        with tempfile.TemporaryDirectory() as directory:
            temporary = Path(directory)
            eeprom = temporary / "eeprom.bin"
            image = temporary / "new.bin"
            backup = temporary / "backup.bin"
            eeprom.write_bytes(old_image)
            image.write_bytes(new_image)
            with simulator_session(
                eeprom, {"UPLOAD_SIM_FALSE_FRAME": "1"}
            ) as port:
                result = self.run_cli(
                    port, "upload", str(image), "--backup", str(backup),
                    "--pixels", "16", "--authorize-write",
                )
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(backup.read_bytes(), old_image)
                self.assertEqual(eeprom.read_bytes(), new_image)

    def test_partial_magic_noise_before_every_response(self) -> None:
        old_image = make_image(255, 0, 0)
        new_image = make_image(0, 255, 0)
        with tempfile.TemporaryDirectory() as directory:
            temporary = Path(directory)
            eeprom = temporary / "eeprom.bin"
            image = temporary / "new.bin"
            backup = temporary / "backup.bin"
            eeprom.write_bytes(old_image)
            image.write_bytes(new_image)
            with simulator_session(
                eeprom, {"UPLOAD_SIM_NOISE": "1"}
            ) as port:
                result = self.run_cli(
                    port, "upload", str(image), "--backup", str(backup),
                    "--pixels", "16", "--authorize-write",
                )
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(backup.read_bytes(), old_image)
                self.assertEqual(eeprom.read_bytes(), new_image)


if __name__ == "__main__":
    unittest.main()
