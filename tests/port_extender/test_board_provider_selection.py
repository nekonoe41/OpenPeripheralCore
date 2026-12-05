"""Check explicit custom board provider selection with the native host compiler."""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
TARGET = ROOT / "targets/pic32cm1216mc00048"


class BoardProviderSelectionTests(unittest.TestCase):
    def test_external_provider_and_conflicting_selection(self):
        cc = os.environ.get("CC", "cc")
        with tempfile.TemporaryDirectory() as d:
            folder = Path(d)
            source = folder / "provider.c"
            source.write_text("""#include <assert.h>
#include "mc_normal_extender.h"
static const mc_normal_extender_board_t custom = { .reviewed = true };
const mc_normal_extender_board_t *mc_normal_extender_board(void) { return &custom; }
int main(void) {
    assert(mc_normal_extender_board() == &custom);
    assert(!mc_normal_extender_unresolved_board.reviewed);
    return 0;
}
""", encoding="utf-8")
            exe = folder / ("provider.exe" if os.name == "nt" else "provider")
            flags = [cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic",
                     "-DMC_NORMAL_EXTENDER_EXTERNAL_BOARD", "-I", str(ROOT / "include"),
                     "-I", str(TARGET), str(TARGET / "mc_normal_extender_board.c")]
            subprocess.run([*flags, str(source), str(ROOT / "src/core/time.c"),
                            "-o", str(exe)], check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=15)
            conflict = subprocess.run([*flags, "-DMC_NORMAL_EXTENDER_EV15N46A",
                                       "-c", "-o", str(folder / "conflict.o")],
                                      capture_output=True, text=True, timeout=60)
            self.assertNotEqual(conflict.returncode, 0)
            self.assertIn("Select only one normal extender board provider", conflict.stderr)


if __name__ == "__main__":
    unittest.main()
