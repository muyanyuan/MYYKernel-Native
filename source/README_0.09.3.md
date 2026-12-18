# MYYKernel Native 0.09.3 — XTAL multi-rate digital probe

Based on 0.09.2, retaining the square desktop, physical keys, power management and 48 kHz low-level test tone. At boot, after the DAC is prepared and ASP/HP are off, independently test 48, 32, 44.1, 88.2, and 96 kHz using I2S1/AHB DMA, each for 120 ms measured against the 16 MHz SYSTIMER. Stop and reset I2S/DMA between rates. No DAC rate reconfiguration or analog playback at new rates. 48 kHz alone gates the existing tone function.

## Logs
`MYYK I2S RATE=<Hz> PCM_PATTERN=<0|1> SRAM_ERR=<n> RESULT=<PASS|FAIL>`
`MYYK I2S MULTIRATE PASS_MASK=1f EXPECT=1f HIGH_RATE=DEFER_APLL PCM_WIRE=UNVERIFIED`

Mask bits 0..4 correspond to 48, 32, 44.1, 88.2, 96 kHz. Each rate checks DMA completion order, DMA errors, EOF rate (±2%), GPIO LRCLK rate (±0.2%), timer validity and immutable source words. Nonzero channel-distinct test words exercise 16/24/32-bit left-aligned packing (not separate wire bit-depth modes). No I2S wire capture: SRAM comparison and model tests do not establish bit-perfect output. DAC remains muted and ASP/HP off during all tests; 48 kHz test tone is unchanged.

XTAL 40 MHz / (N+B/A) /128. SDK minimum integer divider 2 with the retained 128x MCLK strategy; 176.4/192/352.8/384 kHz require a separately validated APLL path as in the original firmware. No APLL or PMU reconfiguration in this release.

## Build
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
```
App-only flash at 0x10000 with existing compatible bootloader/partitions. Back up existing firmware first. See TEST_RESULTS.txt for actual test scope and toolchain limitations.
