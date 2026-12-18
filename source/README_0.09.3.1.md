# MYYKernel Native 0.09.3.1 — S31 APLL digital qualification

Based on the hardware-verified 0.09.3. Preserves desktop, keys, screen power,
48 kHz analog test tone and all five original XTAL probes.

New high-rate DIGITAL ONLY probes:
- 176400 / 352800: APLL target 90.3168 MHz, output divider 0, SDM 0x5081c.
- 192000 / 384000: APLL target 98.304 MHz, output divider 0, SDM 0x5d495.
- I2S integer MCLK division 4 or 2; BCLK divide 2, two 32-bit slots.
- Native APLL-specific PMU strobes, LP clock register setup and bounded
  analog I2C calibration sequence per the local S31 SDK. No CPU/PSRAM
  PLL modifications. Boot-only ownership, no Wi-Fi/BT enabled.
- PCNT0 unit0 on GPIO51 counts LRCLK rising edges in a 60 ms window.
  Hardware counter first cross-qualified at 48 kHz on XTAL. Four APLL
  tests only run if all five original tests and this baseline succeed.
- After each high-rate test stop I2S/DMA and release APLL. Restore XTAL
  and requalify 48 kHz before allowing the existing analog test tone.
- DAC ASP and HP stay OFF throughout these digital probes. No high-rate
  DAC register configuration or high-rate analog playback in this version.
- PCM wire bit order and jitter have not been independently measured.
  DMA source checking is not wire-level bit-perfect verification.

Build:
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
```
Use the existing factory partition only if it matches 0x10000:
```
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
```

Expected (not hardware measured yet):
```
MYYK PCNT BASELINE_48=1
MYYK APLL RATE=176400 TARGET=90316800 SDM=05081c CAL=1 STATUS=...
...
MYYK I2S MULTIRATE PASS_MASK=1f EXPECT=1f HIGH_MASK=0f HIGH_EXPECT=0f RESTORE_48=1 PCM_WIRE=UNVERIFIED
```
If PCNT baseline fails, high-rate tests are skipped. If APLL calibration fails,
remaining high-rate tests are skipped and the 48 kHz XTAL path is rechecked.
High-rate mask bits correspond to 176400, 192000, 352800, 384000 in that order.
Any failed high-rate test is not enabled for analog output.

See TEST_RESULTS.txt. Full ESP-IDF application build and hardware test pending.
