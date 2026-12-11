"""Check C3 waveforms stay within one I/Q quantization LSB after precalculation."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

class FlashTableTests(unittest.TestCase):
    def test_fixed_point_waveforms_within_one_adc_lsb(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            (tmp / 'sdkconfig.h').write_text('#define CONFIG_IDF_TARGET_ESP32C3 1\n')
            objects = []
            for flash, name in ((0, 'runtime'), (1, 'flash')):
                obj = tmp / (name + '.o')
                subprocess.run(['gcc', '-O3', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-DESP_PLATFORM', '-DGODOX_DSP_FLASH_TABLES=' + str(flash),
                    '-Dgodox_dsp_set_profile=set_profile_' + name,
                    '-Dgodox_dsp_generate=generate_' + name,
                    '-Dgodox_dsp_generate_corrected=generate_corrected_' + name,
                    '-I' + str(tmp), '-I' + str(ROOT / 'components/godox_waveform/include'),
                    '-c', str(ROOT / 'components/godox_waveform/godox_dsp.c'), '-o', str(obj)], check=True)
                objects.append(str(obj))
            harness = tmp / 'main.c'
            harness.write_text(r'''
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include "godox_protocol.h"
#include "godox_dsp.h"
bool set_profile_runtime(unsigned, unsigned);
bool set_profile_flash(unsigned, unsigned);
bool generate_runtime(const uint8_t *, size_t, int32_t, uint32_t *, uint32_t *);
bool generate_flash(const uint8_t *, size_t, int32_t, uint32_t *, uint32_t *);
bool generate_corrected_flash(const uint8_t *, size_t, int32_t, int32_t, uint32_t *, uint32_t *);
int main(void) {
    void *scratch = mmap((void *)0x3fca0000, 0x10000, PROT_READ|PROT_WRITE,
                        MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE, -1, 0);
    assert(scratch == (void *)0x3fca0000);
    uint32_t a[GODOX_DSP_WORDS], b[GODOX_DSP_WORDS];
    for (unsigned ch = 1; ch <= 32; ch++) {
        uint32_t hz; unsigned wifi; int32_t offset;
        assert(godox_channel_plan(ch, &hz, &wifi, &offset));
        for (unsigned id = 0; id < 100; id += 99) {
            for (unsigned k = 0; k < 4; k++) {
                uint8_t raw[12], bits[97];
                unsigned n = k == 3 ? 97 : 81;
                godox_command_t cmd[] = {GODOX_PREPARE, GODOX_TEST, GODOX_UNPREPARE};
                if (k == 3) assert(godox_property_frame(id, 1, 0xbc, 70, raw, bits));
                else assert(godox_short_frame(id, cmd[k], raw, bits));
                uint32_t wa, wb;
                assert(generate_runtime(bits, n, offset, a, &wa));
                assert(generate_flash(bits, n, offset, b, &wb));
                assert(wa == wb);
                for (unsigned z = 0; z < GODOX_DSP_WORDS; z++) {
                    int ai = (int)((a[z] & 1023) ^ 512) - 512;
                    int bi = (int)((b[z] & 1023) ^ 512) - 512;
                    int aq = (int)(((a[z] >> 10) & 1023) ^ 512) - 512;
                    int bq = (int)(((b[z] >> 10) & 1023) ^ 512) - 512;
                    if (abs(ai-bi) > 1 || abs(aq-bq) > 1) {
                        fprintf(stderr,"ch=%u id=%u kind=%u sample=%u di=%d dq=%d\n",ch,id,k,z,ai-bi,aq-bq);
                        return 1;
                    }
                }
            }
        }
    }
    uint8_t raw[10], bits[81];
    uint32_t wa, wb;
    assert(godox_short_frame(0, GODOX_TEST, raw, bits));
    assert(generate_flash(bits, 81, 1000000, a, &wa));
    assert(generate_corrected_flash(bits, 81, 1000000, -77000, b, &wb));
    assert(wa == wb && !memcmp(a, b, sizeof a));
    assert(generate_corrected_flash(bits, 81, 1000000, 0, b, &wb));
    assert(wa == wb && memcmp(a, b, sizeof a));
    assert(generate_corrected_flash(bits, 81, 1000000, -250000, b, &wb));
    assert(generate_corrected_flash(bits, 81, 1000000, 250000, b, &wb));
    assert(!generate_corrected_flash(bits, 81, 1000000, 250001, b, &wb));
    assert(!set_profile_flash(4, 48) && !set_profile_flash(1, 385));
    for (unsigned profile = 0; profile < 4; ++profile) {
        assert(set_profile_flash(profile, 384));
        assert(set_profile_runtime(profile, 384));
        int peak = 0;
        for (unsigned ch = 1; ch <= 32; ++ch) {
            uint32_t hz; unsigned wifi; int32_t offset;
            assert(godox_channel_plan(ch, &hz, &wifi, &offset));
            for (unsigned kind = 0; kind < 4; ++kind) {
                uint8_t raw2[12], bits2[97];
                unsigned n = kind == 3 ? 97 : 81;
                godox_command_t cmd[] = {GODOX_PREPARE, GODOX_TEST, GODOX_UNPREPARE};
                if (kind == 3) assert(godox_property_frame(0, 1, 0xbc, 70, raw2, bits2));
                else assert(godox_short_frame(0, cmd[kind], raw2, bits2));
                assert(generate_corrected_flash(bits2, n, offset, 0, a, &wa));
                for (unsigned z = 0; z < GODOX_DSP_WORDS; ++z) {
                    int i = abs((int)((a[z] & 1023) ^ 512) - 512);
                    int q = abs((int)(((a[z] >> 10) & 1023) ^ 512) - 512);
                    if (i > peak) peak = i;
                    if (q > peak) peak = q;
                }
            }
        }
        if (profile & 1) assert(peak > 250 && peak < 512);
        else assert(peak <= 5);
        printf("profile %u peak %d\n", profile, peak);
    }
    return munmap(scratch, 0x10000);
}
''')
            binary = tmp / 'test'
            subprocess.run(['gcc', '-O3', '-I' + str(ROOT / 'components/godox_protocol/include'),
                '-I' + str(ROOT / 'components/godox_waveform/include'), str(harness),
                str(ROOT / 'components/godox_protocol/godox_protocol.c'), *objects,
                '-lm', '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

if __name__ == '__main__':
    unittest.main()
