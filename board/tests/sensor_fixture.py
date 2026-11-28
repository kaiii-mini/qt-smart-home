"""Exercise the installed helper's stdout, diagnostics and exit status."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

HELPER = Path(sys.argv.pop(1)).resolve()


class SensorFixture(unittest.TestCase):
    def run_helper(self, device, env):
        return subprocess.run(
            [str(HELPER)], cwd=device, env=env, capture_output=True,
            timeout=5, check=False,
        )

    def sample(self, temperature, humidity):
        with tempfile.TemporaryDirectory() as device:
            for name, data in (("in_temp_input", temperature),
                               ("in_humidityrelative_input", humidity)):
                if data is not None:
                    (Path(device) / name).write_bytes(data)
            return self.run_helper(device, dict(os.environ, HOME_IIO_DIR=device))

    def test_units_and_boundaries(self):
        for raw, expected in [(b"57300\n", 57.3), (b"0\n", 0), (b"100000\n", 100)]:
            with self.subTest(raw=raw):
                result = self.sample(b"-12500\n", raw)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(json.loads(result.stdout),
                                 {"temperature_c": -12.5, "humidity_pct": expected})

    def test_invalid_input(self):
        for temperature, humidity in [(None, b"40000"), (b"21000", None),
                                      (b"", b"40000"), (b"1x", b"40000"),
                                      (b"21000", b"42.5"), (b"21000", b"-1"),
                                      (b"1" * 100, b"40000"), (b"21000", b"100001")]:
            with self.subTest(temperature=temperature, humidity=humidity):
                result = self.sample(temperature, humidity)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, b"")
                self.assertTrue(result.stderr)

    def test_unconfigured_device(self):
        env = os.environ.copy()
        env.pop("HOME_IIO_DIR", None)
        with tempfile.TemporaryDirectory() as directory:
            result = self.run_helper(directory, env)
            self.assertEqual(result.returncode, 2)
            self.assertIn(b"HOME_IIO_DIR", result.stderr)


if __name__ == "__main__":
    unittest.main()
