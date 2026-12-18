# MYYKernel Native 0.12.3 — source analog qualification and controls

Baseline 0.12.2.1 hardware: 48 kHz VBR MP3 145152 frames fully retired, raw/slot CRC 643fad3c/b702d67c, zero underrun or CRC errors, FPU gate PASS (FS=0 restored, MIE=0 preserved). WAV and FLAC 192 kHz/24 bit previously tested digitally. No wire or analog measurement was provided.

## Update
Use the overlay ZIP on the working 0.12.2.1 project root, preserving third_party/minimp3/minimp3_myy.h and UPSTREAM_SHA256.txt. The full source ZIP has the same external dependency as the previous full ZIP; copy your working header files into it if using that instead. Clean build. Keep `-DMYY_MP3_PLAYER=ON` if testing MP3.

Digital mode is default. Explicit `-DMYY_SOURCE_ANALOG=ON` enables the existing guarded CS43131 low-H output sequence for 32/44.1/48 kHz WAV, FLAC and MP3. `-DMYY_SOURCE_ANALOG_HIGH=ON` additionally enables experimental 88.2/96/176.4/192 kHz analog output **only when SOURCE_ANALOG is also ON**. Start with low rates and a dummy load, not headphones worn. Legacy `-DMYY_WAV_ANALOG=ON` still enables 48 kHz WAV only. Do not enable the high-rate flag until the low-rate output is qualified. No USB DAC, high-voltage output, or gain boost. Start at level 1 (-53 dB), cap level 10 (-44 dB); level 0 is mute. No digital PCM sample scaling.

## Test files and controls
Use a single explicit `MYYPLAY.WAV`, `MYYPLAY.FLAC` or `MYYPLAY.MP3` in the TF root. Retain previous storage-probe music. Boot still runs the existing qualification suites before auto-start. The 36-second new fixtures contain repeating 4 s left 440 Hz / 4 s right 660 Hz / 4 s both, <= -18 dBFS peak before DAC attenuation, with fades. They are not music. WAV and FLAC are 48 kHz 16-bit stereo; MP3 48 kHz 192 kbps CBR decoded to 24-bit. Test one file at a time. First use WAV and a dummy load, then other formats. Verify actual left/right mapping, output amplitude, transients and no DC before wearing headphones. Software log PASS does not establish wire or analog quality.

Desktop mode existing key mapping retained outside source playback. During source playback: screen on: short up/down adjust analog volume 0..10, long down toggles pause/resume. Screen asleep: short up toggles pause/resume; down short or long stops; short up when source inactive and suites qualified reopens the marker from the beginning (not a seek). Both keys toggle screen, long up retains shutdown behavior. Digital mode volume keys retain UI-only behavior. Pause drains already queued valid frames and produces silent blocks, resume continues the exact decoder position. Volume changes also drain then insert silence during mute / stereo write / readback / unmute; therefore not seamless and may create a short audible gap. No changes to original render layout; no progress slider, seek, or library UI yet. Paused DMA remains running. Root service handles DAC transactions outside the UI callback. No arbitrary track selection.

## New logs (expected, not measured)
```
MYYK 0.12.3 S31 source analog qualification and controls RF off
MYYK WAV START ... RATE=48000 BITS=16 ... ANALOG_REQUEST=1
MYYK SOURCE ANALOG OPEN RESULT=PASS RATE=48000 LEVEL=1 ATTEN_DB=-53 WIRE=UNVERIFIED
MYYK SOURCE PAUSE RESULT=PASS PRODUCED=... BOUNDARY=...
MYYK SOURCE RESUME RESULT=PASS PRODUCED=...
MYYK SOURCE VOLUME LEVEL=2 ATTEN_CODE=68 RESULT=PASS
MYYK SOURCE ANALOG CLOSE RESULT=PASS PDN_DONE=1 HP=OFF ASP=OFF
MYYK WAV RESULT=PASS REASON=EOF ... FRAMES=1728000 RETIRED=1728000 DATA_CRC=6528600a SLOT_CRC=044a8a5a CRC_ERR=0 UNDERRUN=0 IRQ_FAULT=0 RESTORE_48=1 ... WIRE=UNVERIFIED
```
FLAC same frame count/CRCs and MD5=PASS. MP3 fixture 1501 MPEG frames / 1729152 PCM frames with gapless OFF; reference decode CRC not available. For STOP expect CANCEL REASON=REQUEST unless a fault occurs. Pausing or volume changes must not alter WAV/FLAC source CRC or valid retired frames at EOF. Output gating uses prior rate-qualified I2S DMA, actual ADC/scope verification still required. Faults assert DAC reset (including direct GPIO reset before stopping TX in the DMA fault ISR), and do not auto-recover analog output; reboot if reset held. Hardware failure may still cause a transient; a dummy load is essential for first qualification.

## Engineering scope
Added per-slot valid-frame accounting on the existing verified recycle path and tail verification; inserted silence not counted in source CRC or retired frames. Source hold is wrap-safe and owned by Core0. Reuse existing CS43131 tone open/close model, volume transaction service points keep silent PCM ring fed. Preserve fixed buffer size, decoder algorithms, FPU gate, sample rates, storage driver and UI geometry. Boot test suite separation, full user controls and high-rate analog qualification remain follow-up work. No complete S31 SDK or actual minimp3 header in this container; host/RV32 declaration compilation is not a hardware link or run. See TEST_RESULTS_0.12.3.txt.
