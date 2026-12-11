"""Compare real C3 DSP words offline (Linux/WSL, gcc; no RF hardware)."""
import argparse
import cmath
import math
from pathlib import Path
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
NFFT = 65536
FS = 40_000_000
LO = 2_412_000_000
HARNESS = r"""
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include "godox_protocol.h"
#include "godox_dsp.h"
int main(int argc, char **argv) {
    assert(argc == 3);
    unsigned scale = (unsigned)atoi(argv[1]);
    int correction = atoi(argv[2]);
    void *scratch = mmap((void *)0x3fca0000, 0x10000, PROT_READ|PROT_WRITE,
                         MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE, -1, 0);
    assert(scratch == (void *)0x3fca0000);
    uint8_t raw[GODOX_FRAME_BYTES], bits[GODOX_FRAME_BITS];
    uint32_t words[GODOX_DSP_WORDS], window;
    assert(godox_short_frame(0, GODOX_TEST, raw, bits));
    for (unsigned profile = 0; profile < 4; ++profile) {
        assert(godox_dsp_set_profile(profile, scale));
        assert(godox_dsp_generate_corrected(bits, sizeof(bits), 1000000,
                                           correction, words, &window));
        assert(fwrite(words, sizeof(uint32_t), GODOX_DSP_WORDS, stdout)
               == GODOX_DSP_WORDS);
    }
    return munmap(scratch, 0x10000);
}
"""


def fft(values):
    """Radix-2 FFT, zero-padded to NFFT; standard library only."""
    a = list(values) + [0j] * (NFFT - len(values))
    j = 0
    for i in range(1, NFFT):
        bit = NFFT >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j ^= bit
        if i < j:
            a[i], a[j] = a[j], a[i]
    size = 2
    while size <= NFFT:
        half = size // 2
        twiddles = [cmath.exp(-2j * math.pi * k / size) for k in range(half)]
        for start in range(0, NFFT, size):
            for k, w in enumerate(twiddles):
                i, j = start + k, start + k + half
                x, y = a[i], a[j] * w
                a[i], a[j] = x + y, x - y
        size *= 2
    return a


def signed10(value):
    return (value & 1023) - 1024 if value & 512 else value & 1023


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scale", type=int, default=384)
    parser.add_argument("--correction-hz", type=int, default=0)
    args = parser.parse_args()
    if not 1 <= args.scale <= 384 or abs(args.correction_hz) > 250000:
        parser.error("scale must be 1..384, correction within +/-250 kHz")
    with tempfile.TemporaryDirectory() as temp:
        tmp = Path(temp)
        (tmp / "sdkconfig.h").write_text("#define CONFIG_IDF_TARGET_ESP32C3 1\n")
        (tmp / "main.c").write_text(HARNESS)
        binary = tmp / "compare"
        subprocess.run([
            "gcc", "-O3", "-std=c11", "-DESP_PLATFORM",
            "-DGODOX_DSP_FLASH_TABLES=1", "-I" + str(tmp),
            "-I" + str(ROOT / "components/godox_protocol/include"),
            "-I" + str(ROOT / "components/godox_waveform/include"),
            str(tmp / "main.c"),
            str(ROOT / "components/godox_protocol/godox_protocol.c"),
            str(ROOT / "components/godox_waveform/godox_dsp.c"),
            "-lm", "-o", str(binary)], check=True)
        data = subprocess.check_output([str(binary), str(args.scale),
                                        str(args.correction_hz)])
    words = struct.unpack("<" + "I" * (len(data) // 4), data)
    count = 16128
    assert len(words) == 4 * count
    print("profile,scale,peak_iq,distinct_codes,peak_mhz,"
          "spur_2412_10_dbc,spur_2413_35_dbc,spur_2417_10_dbc,"
          "out_of_band_dbc")
    freqs = [LO + (k if k < NFFT // 2 else k - NFFT) * FS / NFFT
             for k in range(NFFT)]
    for index, name in enumerate("ABCD"):
        z = [complex(signed10(w), signed10(w >> 10))
             for w in words[index * count:(index + 1) * count]]
        codes = [int(v) for x in z for v in (x.real, x.imag)]
        spec = [abs(x)**2 for x in fft(z)]
        peak = max(spec)
        peak_hz = freqs[spec.index(peak)]
        centre = 2_413_000_000 + args.correction_hz
        inside = sum(p for p, f in zip(spec, freqs) if abs(f - centre) < 500000)
        outside = sum(p for p, f in zip(spec, freqs) if abs(f - centre) >= 500000)
        spurs = [10 * math.log10(max(p for p, f in zip(spec, freqs)
                                       if abs(f - target) <= 56000) / peak)
                 for target in (2_412_100_000, 2_413_350_000, 2_417_100_000)]
        print(f"{name},{args.scale},{max(map(abs, codes))},{len(set(codes))},"
              f"{peak_hz / 1e6:.6f}," + ",".join(f"{v:.2f}" for v in spurs)
              + f",{10 * math.log10(outside / inside):.2f}")


if __name__ == "__main__":
    main()
