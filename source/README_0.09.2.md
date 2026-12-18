# MYYKernel Native 0.09.2 — S31 bounded low-level analog tone probe

Baseline: 0.09.1.1 validated on physical S31 (CPU_HZ=320001291, LR_HZ=48000, DMA_HZ=48000, SEQERR=0). No FreeRTOS driver introduced.

## Operation
- No analog output on boot. Boot still prepares DAC and qualifies 48 kHz I2S1/AHB DMA with digital silence.
- First test with headphones disconnected and preferably an oscilloscope/dummy load. Open MUSIC, wait for the panel animation to settle, then tap TEST TONE (central region x=144..315, y=220..267). One bounded test per tap, no automatic repeat.
- Physical volume keys select the *next test* level, 0..30; 0 is muted and skips the test. Default 15. Low-H profile (original V4.2, nominal 500 mVrms full scale); fixed 750 Hz stereo sine, signed 32-bit, peak 1/16 FS. DAC attenuation 53..24 dB, no high-power profile. Voltage is a nominal estimate, not measured. Initial listening should use a low level with headphones off ears.
- Start I2S with immutable tone ring while DAC is still muted and ASP/HP off. Check 40 ms digital progression; check again during DAC power-up and before unmute. Apply original low-H and pop-free setup, then open ASP, HP, wait 12 ms, clear pop-free setup, set both channels to capped volume, unmute.
- Play 450 ms observation window; mute, wait 150 ms, HP off, wait 20 ms, ASP off, volume FF, restore pop-free register setup; stop I2S and AHB DMA last. DAC XTAL stays enabled, safe state F6. On control or clock fault, reset DAC, stop I2S and disable later tests until reboot (except existing power-off recovery path).
- A short synchronous probe on Core0, not a continuous player: touch and keys are not polled during the bounded tone sequence, Core1 still owns rendering. No automatic output after screen sleep/wake. Actual pop suppression, waveform/channel ordering and output level remain unverified.
- UI clock now 320 MHz per measured CPU frequency; TE display conversion uses /320. Previous cycle-based guards and scan budgets retained; not a system-wide clock abstraction.

## Build
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
idf.py -p COM3 monitor
```
Only app partition at original verified 0x10000; source ZIP is not a flashable image.

## Diagnostics
Expected on a successful test (examples, not real board readings):
```
MYYK TONE REQUEST LEVEL=15 (bounded low output)
MYYK TONE DAC ON ATTEN=4e HP=LOW-H ASP=ON
MYYK TONE RESULT=PASS EOF=... LR=... CLOCK_FAULT=0 HP=OFF ASP=OFF I2S=STOPPED
```
`PASS` covers register operations and digital progress only, not measured analog quality. A failure holds DAC reset low. Do not compensate for missing sound by increasing hardware gain.

## Validation
See TEST_RESULTS.txt. S31 cross compilation and relocatable link passed; full ESP-IDF firmware link and physical analog test not performed.
