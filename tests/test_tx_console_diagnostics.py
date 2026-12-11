"""Host-side validation of the Arduino diagnostic case planner and console."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class DiagnosticConsoleTests(unittest.TestCase):
    def test_coarse_fine_and_abort(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            (tmp / "Arduino.h").write_text(r"""
#pragma once
#include <cstdint>
#include <cstddef>
#include "esp_err.h"
#define LOW 0
#define INPUT_PULLUP 2
struct FakeSerial {
    void begin(unsigned) {}
    int available() { return 0; }
    int read() { return 0; }
    template<class T> void print(T) {}
    template<class T> void println(T) {}
    template<class... T> void printf(const char*, T...) {}
};
extern FakeSerial Serial;
extern unsigned abort_after, fired;
inline int digitalRead(unsigned) { return fired >= abort_after ? LOW : 1; }
inline void pinMode(unsigned, unsigned) {}
inline void delay(unsigned) {}
extern uint32_t fake_ms;
inline uint32_t millis() { return fake_ms; }
inline uint32_t micros() { return fake_ms * 1000; }
inline const char* esp_err_to_name(esp_err_t) { return "status"; }
""")
            source = tmp / "test.cpp"
            source.write_text(r"""
#include <cassert>
#include <vector>
#include <climits>
#include "main.cpp"
FakeSerial Serial;
uint32_t fake_ms;
unsigned abort_after = UINT_MAX, fired = 0;
struct Case { unsigned ch,id,group,power,mode,gap; int corr; };
static Case current;
static std::vector<Case> synced, tested;
static bool fail_sync;
static std::vector<int32_t> rf_corr;
static std::vector<bool> rf_kind;
esp_err_t godox_tx_set_test_repeats(unsigned, unsigned) { return ESP_OK; }
esp_err_t godox_tx_set_dsp(unsigned profile, unsigned scale) {
    return profile <= 3 && scale >= 1 && scale <= 384 ? ESP_OK : ESP_ERR_INVALID_ARG;
}
static std::vector<unsigned> rf_probes;
static std::vector<unsigned> long_probe_modes, long_probe_windows;
static std::vector<unsigned> phy_channels, phy_modes;
static bool trace_seen;
static std::vector<unsigned> ref_channels;
static std::vector<bool> ref_cw;
static bool ref_active;
static unsigned ref_stops, ref_pulses;
esp_err_t rf_reference_start(bool cw, unsigned ch) {
    assert(!ref_active); ref_active=true; ref_channels.push_back(ch); ref_cw.push_back(cw);
    return ESP_OK;
}
esp_err_t rf_reference_pulse(void) { assert(ref_active); ++ref_pulses; return ESP_OK; }
esp_err_t rf_reference_stop(void) { assert(ref_active); ref_active=false; ++ref_stops; return ESP_OK; }
esp_err_t godox_tx_rf_probe_channel(unsigned ch, unsigned mode, unsigned scale, uint32_t window, bool trace) {
    assert(ch >= 1 && ch <= 11 && mode <= 5 && scale >= 1 && scale <= 384 && window == 20000);
    phy_channels.push_back(ch); phy_modes.push_back(mode); trace_seen = trace;
    return ESP_OK;
}
esp_err_t godox_tx_rf_probe_long(unsigned mode, unsigned scale, uint32_t window) {
    assert(mode <= 5 && scale >= 1 && scale <= 384);
    long_probe_modes.push_back(mode); long_probe_windows.push_back(window);
    return ESP_OK;
}
esp_err_t godox_tx_rf_probe(unsigned mode, unsigned scale) {
    assert(mode <= 5 && scale >= 1 && scale <= 384);
    rf_probes.push_back(mode); return ESP_OK;
}
esp_err_t godox_tx_rf_frame(bool prepare, int32_t corr) {
    rf_kind.push_back(prepare); rf_corr.push_back(corr); return ESP_OK;
}
esp_err_t godox_tx_configure(unsigned ch,unsigned id,unsigned group,unsigned power) {
    if (ch < 1 || ch > 32 || id > 99 || group > 5 || power > 7) return ESP_ERR_INVALID_ARG;
    current.ch=ch; current.id=id; current.group=group; current.power=power; return ESP_OK;
}
esp_err_t godox_tx_set_diagnostics(int32_t corr,unsigned mode,unsigned gap) {
    current.corr=corr; current.mode=mode; current.gap=gap; return ESP_OK;
}
esp_err_t godox_tx_sync_power() {
    synced.push_back(current); return fail_sync ? ESP_FAIL : ESP_OK;
}
esp_err_t godox_tx_fire() {
    tested.push_back(current); fired++; return ESP_OK;
}
static void check(unsigned count) {
    assert(synced.size()==count && tested.size()==count);
    for (unsigned i=0;i<count;i++) {
        auto a=synced[i], b=tested[i];
        assert(a.ch==1 && a.id==0 && a.group==1 && a.power>=3 && a.power<=7);
        assert(a.corr==b.corr && a.power==b.power && a.mode==b.mode && a.gap==b.gap);
        for (unsigned d=1;d<=3 && d<=i;d++) assert(a.power!=synced[i-d].power);
    }
    assert(current.corr==0 && current.mode==1 && current.gap==20 && current.power==7);
}
static void reset() { synced.clear(); tested.clear(); fired=0; }
int main() {
    setup(); assert(dsp_profile == 3 && dsp_scale == 48);
    command("b"); assert(dsp_profile == 1 && dsp_scale == 48);
    command("l 384"); assert(dsp_scale == 384);
    command("d"); assert(dsp_profile == 3);
    command("l 385"); assert(dsp_scale == 384);
    command("a"); command("l 48"); assert(dsp_profile == 0 && dsp_scale == 48);
    command("w 250 1"); assert(sweep_kind == 1);
    for (unsigned i = 0; i < 20; ++i) { fake_ms += 250; sweep_tick(); }
    assert(!sweep_kind);
    command("r 250 1");
    for (unsigned i = 0; i < 20; ++i) { sweep_tick(); fake_ms += 250; }
    assert(!sweep_kind && rf_probes.size() == 6);
    for (unsigned i = 0; i < 6; ++i) assert(rf_probes[i] == i);
    command("r3"); assert(sweep_kind == 3); command("s"); assert(!sweep_kind);
    command("v 250 1"); assert(sweep_kind == 4);
    for (unsigned i = 0; i < 40; ++i) { sweep_tick(); fake_ms += 250; }
    assert(!sweep_kind && long_probe_modes.size() == 17);
    assert(long_probe_modes[0] == 0);
    const unsigned modes[] = {1,5,3,4}, windows[] = {380,1000,5000,20000};
    for (unsigned i = 1; i < 17; ++i) {
        assert(long_probe_modes[i] == modes[(i-1)%4]);
        assert(long_probe_windows[i] == windows[(i-1)/4]);
    }
    command("v"); assert(sweep_kind == 4); command("s"); assert(!sweep_kind);
    command("h 250 1"); assert(sweep_kind == 5);
    for (unsigned i = 0; i < 40; ++i) { sweep_tick(); fake_ms += 250; }
    assert(!sweep_kind && phy_channels.size() == 18);
    const unsigned hm[] = {0,1,3};
    for (unsigned i = 0; i < 18; ++i) {
        assert(phy_channels[i] == 1 + 2*(i/3));
        assert(phy_modes[i] == hm[i%3]);
    }
    command("reg"); assert(trace_seen && phy_channels.back()==1 && phy_modes.back()==3);
    command("reg 7 0"); assert(trace_seen && phy_channels.back()==7 && phy_modes.back()==0);
    command("h"); command("s"); assert(!sweep_kind);
    command("wifi 250 1");
    for (unsigned i=0; i<20; ++i) { sweep_tick(); fake_ms += 250; }
    assert(!sweep_kind && !ref_active && ref_channels.size()==6 && ref_stops==6);
    command("cw 250 1");
    for (unsigned i=0; i<20; ++i) { sweep_tick(); fake_ms += 250; }
    assert(!sweep_kind && !ref_active && ref_channels.size()==12 && ref_stops==12);
    for (unsigned i=0; i<12; ++i) {
        assert(ref_channels[i]==1+2*(i%6)); assert(ref_cw[i]==(i>=6));
    }
    command("cw"); sweep_tick(); assert(ref_active); command("s"); assert(!ref_active);
    phy_channels.clear(); phy_modes.clear();
    command("iq 250 1");
    for (unsigned i=0; i<20; ++i) { sweep_tick(); fake_ms += 250; }
    assert(!sweep_kind && phy_channels.size()==6);
    for (unsigned i=0; i<6; ++i) assert(phy_channels[i]==1+2*i && phy_modes[i]==3);
    rf_corr.clear(); rf_kind.clear(); fake_ms = 0;
    command("diag"); check(60);
    const int expected[]={-77,0,-50,50,-100,100,-150,150,-200,200,-250,250};
    for(unsigned i=0;i<60;i++) assert(synced[i].corr==expected[i/5]*1000);
    reset(); command("fine"); check(42);
    for(unsigned i=0;i<42;i++) {
        int corr=i<21 ? -100+10*int(i) : 100-10*int(i-21);
        assert(synced[i].corr==corr*1000 && synced[i].mode==0);
    }
    reset(); command("fine 1 0 1"); check(21);
    for(auto a:synced) assert(a.mode==1 && a.gap==0);
    reset(); abort_after=2; command("fine"); check(2);
    reset(); abort_after=UINT_MAX; fail_sync=true; command("fine");
    assert(synced.size()==1 && tested.empty());
    reset(); fail_sync=false; command("diag 1 0 1 2"); assert(synced.empty());
    command("f 2413.02"); command("t 3 100");
    assert(rf_running); command("d"); assert(dsp_profile == 0); rf_tick(); assert(rf_kind.size()==1 && !rf_kind[0] && rf_corr[0]==20000);
    fake_ms=99; rf_tick(); assert(rf_kind.size()==1);
    fake_ms=100; rf_tick(); assert(rf_kind.size()==2);
    command("fire"); assert(tested.empty());
    fake_ms=200; rf_tick(); assert(rf_kind.size()==3 && !rf_running);
    command("rf_prepare 2 100"); rf_tick(); assert(rf_kind.back());
    command("rf_stop"); fake_ms=400; rf_tick(); assert(rf_kind.size()==4 && !rf_running);
    command("rf_test 0 100"); assert(!rf_running);
    command("rf_freq 2414"); assert(rf_correction==20000);
    command("rf_test 2 100"); abort_after=0; rf_tick(); assert(!rf_running && rf_kind.size()==4);
}
""")
            binary = tmp / "test"
            subprocess.run([
                "g++", "-std=c++11", "-Wall", "-Wextra", "-Werror",
                "-I" + str(tmp), "-I" + str(ROOT / "tests/host/include"),
                "-I" + str(ROOT / "tx-arduino/main"),
                "-I" + str(ROOT / "tx-arduino/components/godox_tx"),
                str(source), "-o", str(binary),
            ], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()
