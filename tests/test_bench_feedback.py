"""Host tests for the BOOT feedback state machine and counters."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r"""
#include <assert.h>
#include "bench_feedback.h"
int main() {
    BenchFeedback b(0);
    b.update(false, 2000);
    assert(b.clicks == 0 && !b.pending() && !b.cancelled);
    b.update(true, 2100); b.update(false, 2105);
    b.update(true, 2110); b.update(true, 2140);
    b.update(false, 2200); b.update(true, 2205);
    b.update(false, 2210); b.update(false, 2240);
    assert(b.clicks == 1 && !b.pending() && !b.cancelled);
    b.update(true, 2300); b.update(true, 2330);
    b.update(false, 2400); b.update(false, 2430);
    assert(b.clicks == 2 && !b.pending());
    b.update(true, 2500); b.update(true, 2530);
    b.update(true, 3199); assert(!b.cancelled && b.pending());
    b.update(true, 3200); assert(b.cancelled && b.clicks == 2);
    b.update(false, 3300); b.update(false, 3330);
    assert(b.clicks == 2);
    BenchFeedback late(0);
    late.update(true, 1990); assert(late.pending());
    late.update(true, 2020); late.update(false, 2100);
    late.update(false, 2130); assert(late.clicks == 1 && !late.pending());
    BenchFeedback wrap(0xfffffff0u);
    wrap.update(true, 0xfffffff5u); wrap.update(true, 19);
    wrap.update(false, 80); wrap.update(false, 110);
    assert(wrap.clicks == 1 && !wrap.cancelled);
    BenchStats s;
    ++s.attempted; s.record(0);
    ++s.attempted; s.record(1);
    ++s.attempted; s.record(2);
    ++s.attempted; ++s.tx_error;
    ++s.attempted; // aborted shot
    assert(s.scored() == 3 && s.unscored() == 1);
    assert(s.missed == 1 && s.single == 1 && s.multiple == 1);
}
"""
class BenchFeedbackTests(unittest.TestCase):
    def test_button_and_stats(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp)/"test.cpp"
            binary = Path(tmp)/"test"
            source.write_text(HARNESS)
            subprocess.run(["g++", "-std=c++11", "-Wall", "-Wextra", "-Werror",
                            "-I"+str(ROOT/"tx-arduino/main"), str(source),
                            "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)
if __name__ == "__main__":
    unittest.main()
