# MYYKernel Native 0.09 — S31 CS43131 safe control probe

Base: Native 0.08.9.2. Square display, native dual-core renderer, physical keys and panel power behavior retained. See README_0.08.9.2.md for power-key operations and constraints.

## Scope
This is the first **control-plane** audio stage, not a playable audio engine. A native, bounded GPIO open-drain I2C implementation on the DAC-only bus, with no FreeRTOS or IDF I2C driver. Core0 owns DAC control; Core1 remains the display worker. Fixed 7-bit device address 0x30; 24-bit MAP + control 0x00, repeated START for reads, one byte per transaction, ACK checks, bounded clock-stretch wait, STOP/release on error. GPIO53 hardware reset low 5ms, high then 10ms wait. The bus is intentionally slow for bring-up, not the 400kHz production configuration.

Board reference: MYYPlayer_V42_PO_LO_Pause_Fix_Full.zip, `ideas_and_exps/reference_docs/hardware_v1.md`, `main/core/hardware/audio/cs43131.c`, `main/core/hardware/audio/audio.c`. The header `cs43131.h` contains legacy pin comments; the S31 board document and actual C implementation agree on GPIO54 SCL, GPIO55 SDA, GPIO53 RESET, GPIO52 BCLK, GPIO51 WS, GPIO50 DIN. Only the first three are configured by this version. Internal 24.576MHz crystal, no host MCLK pin.

## Initialization
1. Reset and read 43/13/10 chip ID at 0x010000..2. Require ASP, HP and XTAL power-down bits set before any register writes.
2. Set and read back mute EF and both digital volume FF. These remain unchanged.
3. Set crystal bias 04, read sticky INT_STATUS1, clear only XTAL PDN bit, wait 10ms. Select direct MCLK 00 and wait 1ms.
4. Configure 48kHz ASP, 32-bit slot format, Philips slave frame, channel positions/sizes, original fast minimum-phase filter 02 and default path 00. Read back critical fields.
5. Final verification includes ASP/HP still powered down, crystal enabled by register state, and mute/volume configuration. This does not measure crystal oscillation or actual I2S waveforms.

No analog full-scale or class-H writes, no ASP or HP domain enable, no I2S clock/data, no sound generation, no DAC volume changes from physical keys, no new PMU rail or charge configuration. If any operation fails, assert RESET low, print the failure and continue the UI; do not retry repeatedly. Existing board rails are assumed to supply the DAC. If ID fails, investigate rails and reset/bus on the actual board before changing PMU settings.

When requesting shutdown, hold DAC reset before PMU power cut. If power remains after 300ms, recover DAC preparation once if it had been prepared, and allow both-key wake. Screen sleep alone does not reset DAC. No production audio shutdown needed yet because HP/ASP never enabled. No USB charge-only mode or real audio playback.

## Build / flash
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
idf.py -p COM3 monitor
```
Preserve original bootloader/partition table and backup; app-only flash assumes known factory partition. Disconnect earphones during first bring-up. Full IDF image link and real hardware test not performed here.

Expected successful log (PWR F6 assumes reset FE):
```
MYYK DAC I2C1 ADDR=30 SCL=1 SDA=1 ID=43/13/10 READS=32 WRITES=17
MYYK DAC PREPARED PWR=f6 MCLK=00 RATE=02 LEN=04 ASP=0c FRAME=0a
MYYK DAC SAFE MUTE=ef VOL=ff/ff FILTER=02 HP=OFF ASP=OFF I2S=NOT_STARTED
MYYK AUDIO prepared=1 playback=0 HP=OFF ASP=OFF
```
A FAIL line reports numerical stage (0 reset, 1 identity, 2 power guard, 3 silence, 4 crystal, 5 MCLK, 6 ASP configuration, 7 final), register, expected/actual/mask and reset state. Unreadable values are not measurements. The AUDIO heartbeat reports policy when not prepared, not independent physical measurement.

Next stage: native I2S1 clock and DMA (zero stream first), measured 48kHz LRCK and 3.072MHz BCLK, digital sample order and underrun validation, then safe HP power-up and low-level sound with muted start. Later 44.1/48 families and high-rate qualification, PCM ring scheduling, bit-exact stream and audio/graphics concurrency.
