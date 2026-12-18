# MYYKernel Native 0.09.3.3 — DAC rate selection + 384k DMA soak

Baseline 0.09.3.2: user reported nine I2S rate passes, APLL restore and touch recovery.

- Select each corresponding CS43131 ASP_SPRATE code (0x01000B, codes 0..8)
  before starting I2S. Source: original V4.2 cs43131.c and Cirrus Logic
  DS1155F2, section 7.1.7, p.114.
- Verify safe power/mute/volume and existing MCLK/slot/interface settings;
  write only sample rate and check readback. On I2C/guard failure, hold reset.
- Preserve 24.576 MHz direct DAC MCLK and existing I2S XTAL/APLL plans.
- After all high rates pass, run one uninterrupted ~1 s 384 kHz immutable
  nonzero PCM pattern ring. Check descriptor order, elapsed hardware time,
  DMA pace, error flags, and source SRAM. ASP/HP stay powered down.
- Restore and verify DAC and I2S at 48 kHz; existing low-level test tone
  remains 48 kHz only. A high-rate failure does not permit high-rate audio.
- No wire capture, no high-rate analog output, no live rate changes during
  playback, no dynamic DMA refill or concurrent UI/audio service yet.
- Touch recovery, power management and graphics are unchanged.

## Build
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
```
Use the existing compatible bootloader and partition layout. No complete BIN
is supplied. First hardware test with no headphones connected.

## Expected qualification summary (not measured)
```
MYYK DAC MULTIRATE LOW_MASK=1f HIGH_MASK=0f RESTORE_48=1 HP=OFF ASP=OFF
MYYK I2S SOAK RATE=384000 TICKS=... EOF=... DMA_HZ=... SEQERR=0 RAW=... SRAM_ERR=0 HUNG=0 RESULT=PASS
MYYK I2S MULTIRATE PASS_MASK=1f EXPECT=1f HIGH_MASK=0f HIGH_EXPECT=0f RESTORE_48=1 SOAK_384=1 PCM_WIRE=UNVERIFIED
```
The soak line is printed before the summary. EOF should be close to 1500.
A 48 kHz recovery is independently checked even if a higher rate fails.
See TEST_RESULTS.txt for actual host and cross-compilation results.
