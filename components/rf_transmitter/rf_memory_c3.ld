/* Static placement must not reach C3 RF SRAM Bank 1 (0x3fca0000..0x3fcc0000)
 * or its IRAM alias (0x403a0000..0x403c0000), because MAC_DUMP ownership bit 2
 * hands the entire 128 KiB Bank 1 to the RF block during TX/RX bursts. */
ASSERT(_iram_end <= 0x403a0000, "Application IRAM overlaps C3 RF SRAM Bank 1 alias")
ASSERT(_bss_end <= 0x3fca0000, "Application DRAM overlaps C3 RF SRAM Bank 1")
