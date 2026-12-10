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
inline uint32_t millis() { return 0; }
inline const char* esp_err_to_name(esp_err_t) { return "status"; }
""")
            source = tmp / "test.cpp"
            source.write_text(r"""
#include <cassert>
#include <vector>
#include <climits>
#include "main.cpp"
FakeSerial Serial;
unsigned abort_after = UINT_MAX, fired = 0;
struct Case { unsigned ch,id,group,power,mode,gap; int corr; };
static Case current;
static std::vector<Case> synced, tested;
static bool fail_sync;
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
    assert(current.corr==-77000 && current.mode==0 && current.gap==20 && current.power==7);
}
static void reset() { synced.clear(); tested.clear(); fired=0; }
int main() {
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
