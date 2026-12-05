"""Compile the full compatibility source with native GPIO stubs in two modes."""
from __future__ import annotations
import os
import pathlib
import shlex
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]

class GpioReleaseTests(unittest.TestCase):
    def test_strict_and_explicit_sequential_modes(self):
        compiler = shlex.split(os.environ.get("CC", "cc"))
        if not compiler or not shutil.which(compiler[0]):
            self.fail("A C compiler is required for release regression validation")
        with tempfile.TemporaryDirectory() as directory:
            for sequential in (0, 1):
                with self.subTest(sequential=sequential):
                    output = pathlib.Path(directory) / f"gpio-{sequential}"
                    args = [*compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                            f"-DMCU_HAL_STM32_ALLOW_SEQUENTIAL_GPIO_MASKS={sequential}",
                            "-Iinclude", "-Icompat/stm32-hal/include",
                            "compat/stm32-hal/src/stm32_hal_compat.c",
                            "tests/release/test_gpio_release.c", "-o", str(output)]
                    subprocess.run(args, cwd=ROOT, check=True, timeout=90)
                    subprocess.run([str(output)], cwd=ROOT, check=True, timeout=15)

if __name__ == "__main__":
    unittest.main()
