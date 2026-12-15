#!/usr/bin/env python3
"""Exercise the v2 host tools against independent fixtures, without hardware."""

from contextlib import redirect_stderr, redirect_stdout
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

import test_show_image_v2_vectors as vectors

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import scenario_compiler as compiler  # noqa: E402
import scenario_disassembler as decoder  # noqa: E402
import scenario_uploader as uploader  # noqa: E402


class ShowToolTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.image = self.root / 'show.bin'
        self.output = self.root / 'sources'

    def test_round_trip_all_positive_vectors(self):
        for name, data in vectors.valid_vectors().items():
            with self.subTest(name=name):
                image = decoder.parse_image(data)
                self.assertEqual((image.storage_version, image.capacity, image.pixels), (2, 4096, 20))
                programs = [compiler.compile_scenario(s.source, 20) for s in image.scenarios]
                self.assertEqual(compiler.build_image(programs, 20, storage_version=2), data)

    def test_reject_all_negative_vectors(self):
        for name, data in vectors.invalid_vectors().items():
            with self.subTest(name=name), self.assertRaises(decoder.DisassembleError):
                decoder.parse_image(data)

    def test_six_sources_and_manifest(self):
        names = ('mist', 'christmas-lights', 'rainbow-breathe', 'rainbow-flow',
                 'red-green-blue', 'snowfall')
        sources = [str(ROOT / 'scenarios' / (name + '.asm')) for name in names]
        with redirect_stdout(io.StringIO()) as out:
            self.assertEqual(compiler.main(['--format', 'v2', '--pixels', '20',
                                            '-o', str(self.image), *sources]), 0)
            self.assertEqual(decoder.main([str(self.image), '-o', str(self.output)]), 0)
        self.assertIn('1040/4096 bytes used, 3056 bytes free', out.getvalue())
        manifest = json.loads((self.output / 'manifest.json').read_text())
        self.assertEqual(manifest['storageVersion'], 2)
        self.assertEqual(manifest['instructionVersion'], 1)
        self.assertEqual(manifest['capacity'], 4096)
        self.assertEqual(manifest['scenarioCount'], 6)
        self.assertEqual(manifest['imageLength'], 1040)
        self.assertEqual(manifest['sha256'],
                         '96d7821818e2d8f0b29fffff3f943b346dded6da7b09ca23a1119ff47ef0b986')
        files = [self.output / entry['file'] for entry in manifest['scenarios']]
        rebuilt, sizes = compiler.compile_files(files, 20, storage_version=2)
        self.assertEqual(sizes, [490, 174, 132, 138, 31, 35])
        self.assertEqual(rebuilt, self.image.read_bytes())
        with redirect_stdout(io.StringIO()) as out:
            self.assertEqual(decoder.main([str(self.image), '--scenario', '5']), 0)
        self.assertEqual(out.getvalue(), files[5].read_text())

    def test_format_and_extent_must_agree(self):
        legacy = compiler.build_image([b'\0'], 20)
        self.assertEqual(legacy, compiler.build_image([b'\0'], 20, storage_version=1))
        full = vectors.valid_vectors()['512']
        for bad in (legacy.ljust(4096, b'\xff'), full[:512]):
            with self.assertRaisesRegex(decoder.DisassembleError, 'storage version'):
                decoder.parse_image(bad)
        with self.assertRaises(compiler.CompileError):
            compiler.build_image([b'\0'], 20, storage_version=3)

    def test_oversize_or_incompatible_preserves_output(self):
        source = self.root / 'example.asm'
        self.image.write_bytes(b'previous')
        for fmt, pixels, clears, reason in [([], 20, 492, 'exceeds 512 by 1'),
                                            (['--format', 'v2'], 16, 1, '20 pixels'),
                                            (['--format', 'v2'], 20, 4076, 'exceeds 4096 by 1'),
                                            (['--format', 'v2'], 20, 65536, 'exceeds 4096')]:
            source.write_text('CLEAR\n' * clears + 'END\n')
            with self.subTest(reason=reason), redirect_stderr(io.StringIO()) as err:
                self.assertEqual(compiler.main([*fmt, '--pixels', str(pixels),
                                                '-o', str(self.image), str(source)]), 1)
                self.assertIn(reason, err.getvalue())
                self.assertEqual(self.image.read_bytes(), b'previous')

    def test_invalid_second_entry_blocks_all_output(self):
        self.image.write_bytes(vectors.invalid_vectors()['pixel-index'])
        with redirect_stderr(io.StringIO()), redirect_stdout(io.StringIO()) as out:
            for args in (['--scenario', '0'], ['-o', str(self.output)]):
                self.assertEqual(decoder.main([str(self.image), *args]), 1)
        self.assertEqual(out.getvalue(), '')
        self.assertFalse(self.output.exists())

    def test_legacy_upload_rejects_v2_before_io(self):
        data = vectors.valid_vectors()['512']
        self.image.write_bytes(data)
        backup = self.root / 'backup.bin'
        with mock.patch.object(uploader, 'PosixSerialTransport') as port, \
                redirect_stderr(io.StringIO()) as err:
            self.assertEqual(uploader.main(['--port', 'unused', 'upload', str(self.image),
                                            '--backup', str(backup), '--authorize-write']), 1)
            self.assertIn('requires v1', err.getvalue())
            port.assert_not_called()
        transport = mock.Mock()
        with self.assertRaisesRegex(decoder.DisassembleError, 'requires v1'):
            uploader.UploadClient(transport).upload(data, backup)
        self.assertEqual(transport.mock_calls, [])
        self.assertFalse(backup.exists())


if __name__ == '__main__':
    unittest.main()
