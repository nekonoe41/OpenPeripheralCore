"""Portable discovery required by the Windows local Touch build guide."""
import os
import pathlib
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
import mcu


class TouchBuildDiscoveryTests(unittest.TestCase):
    def test_windows_executable_and_exact_pack_with_spaces(self):
        with tempfile.TemporaryDirectory() as temp:
            root = pathlib.Path(temp)
            compiler = root / "Program Files" / "Microchip" / "xc-dsc" / "bin"
            compiler.mkdir(parents=True)
            (compiler / "xc-dsc-gcc.exe").write_bytes(b"fixture; never executed")
            (compiler / "xc-dsc-bin2hex.exe").write_bytes(b"fixture; never executed")
            pack = root / "packs" / "dsPIC33AK-MP_DFP"
            linker = pack / "xc16/support/dsPIC33A/gld/p33AK512MPS506.gld"
            linker.parent.mkdir(parents=True)
            linker.write_bytes(b"fixture; never executed")
            with patch.dict(os.environ, {"XCDSC_ROOT": str(compiler.parent),
                                         "DSPIC33AK_MP_DFP_ROOT": str(pack)}):
                actual = mcu.resolve_dsc_toolchain("DSPIC33AK_MP_DFP_ROOT", linker.name)
            self.assertEqual(actual, (compiler / "xc-dsc-gcc.exe", pack / "xc16",
                                      compiler / "xc-dsc-bin2hex.exe", linker))


if __name__ == "__main__":
    unittest.main()
