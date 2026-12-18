# MYYKernel Native 0.09.3.2 — Touch recovery + APLL qualification

Fixes the boot dependency reported on 0.09.3.1: CST820 ID=00 ACK=0
SCL=1 SDA=0 -> UI PROBE FAIL -> watchdog reboot.

- GPIO47/48 remain open-drain; release SDA and clock SCL at most nine
  recovery pulses, then issue STOP. Each clock-high wait is bounded.
- Reset only CST820 GPIO46, hold 200ms, wait 200ms after release; clear
  bus before and after release. Require known board ID b7.
- Three boot attempts with watchdog fed during bounded waits. On failure
  keep touch in reset and attempt to release shared bus for AXP2101.
- DAC and digital I2S/APLL tests are no longer gated by touch detection.
- Desktop continues in degraded mode when touch is offline. Retry every
  5 seconds while screen is awake; runtime read failures also trigger retry.
- If AXP2101 access fails, down GPIO61 remains independently available;
  retry PMU initialization every 5 seconds, discard stale key events.
  Software power-off remains blocked if power status cannot be read.
- No changes to APLL, I2S, DMA, DAC sequence, rail or charging parameters.
- No changes to watchdog timeout or disable settings. Hardware may
  still hold SDA low even in reset; no software guarantee of recovery.
  A retry can briefly block input on Core0 (~420ms).
- Other fatal display/render failures retain original watchdog behavior.

## Build
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
```
Only flash the existing factory partition at 0x10000 if layout matches.

## Logs
```
MYYK TOUCH RECOVER try=1 hold_clear=... release_clear=... pulses=.../...
MYYK TOUCH CST820 ID=b7 ACK=1 INT=1 SCL=1 SDA=1
```
If stuck:
```
MYYK TOUCH OFFLINE reset=LOW bus_idle=... pulses=...
MYYK TOUCH DEGRADED: continue DAC/I2S/APLL and desktop
```
APLL summary (expected, not measured):
```
MYYK I2S MULTIRATE PASS_MASK=1f EXPECT=1f HIGH_MASK=0f HIGH_EXPECT=0f RESTORE_48=1 PCM_WIRE=UNVERIFIED
```
See README_0.09.3.1.md for unchanged audio probe details. High-rate
qualification is still digital only; DAC HP/ASP remain off.
