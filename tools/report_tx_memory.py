"""Report linked SRAM sections, even when an RF overlap assertion aborts linking."""
import re
import sys
from pathlib import Path
p = Path(sys.argv[1])
if not p.exists():
    print("Linker map not produced")
    sys.exit(0)
text = p.read_text()
for line in text.splitlines():
    if re.match(r"^\.(?:dram|iram|noinit)", line) or re.search(r"0x[0-9a-f]+\s+_(?:bss_end|data_end|iram_end)\b", line):
        print(line)
entries = []
for m in re.finditer(r"^\s+(\S+)\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+([^\n]+)", text, re.M):
    name, addr, size, obj = m.groups()
    if 0x3fc80000 <= int(addr, 16) < 0x3fce0000 and int(size, 16) >= 256:
        entries.append((int(size, 16), addr, name, obj))
print("Largest linked DRAM contributions:")
for size, addr, name, obj in sorted(entries, reverse=True)[:40]:
    print(size, addr, name, obj)
