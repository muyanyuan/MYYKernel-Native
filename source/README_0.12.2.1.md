# MYYKernel Native 0.12.2.1 — MP3 scoped FPU recovery

## Hardware evidence (user 0.12.2)
All prior qualification suites passed. 48 kHz VBR, 24-bit output, stereo, 145152 expected PCM frames. DAC selection passed. Fatal `cause=30000002 pc=40034578 val=14812e27`, ELF points to `mp3dec_decode_frame`, instruction `fsw fs0,348(sp)`. This matches an FS=Off illegal instruction in the hard-float root context. The user's FS diagnosis is consistent; the excerpt itself contains no mstatus dump. No change to the exception handler or ignoring illegal instructions.

## Install (recommended: overlay your working project)
The full source ZIP is based on the original delivered 0.12.2 project, which did not include minimp3. Use the separate overlay ZIP over your already successfully compiled 0.12.2 project root (contains kernel, ports, tools); overwrite matching files. It does NOT contain or overwrite third_party/minimp3. Keep your existing prepared minimp3_myy.h and UPSTREAM_SHA256.txt. Repack and do a clean build with -DMYY_MP3_PLAYER=ON. If using the full ZIP instead, copy those existing dependency files into third_party/minimp3/ first. No need to download again or regenerate your working header.

## Implementation
- Integer/pointer-ABI assembly gates for `mp3_decoder_reset`, `mp3_decoder_frame`, `mp3_pack24`, enabled only with MP3. Separate body symbols under ESP_PLATFORM; host API unchanged.
- Atomic CSR set of FS bits before any floating-point instruction or hard-float C prologue; readback; default rounding RNE and cleared flags. No MIE masking, no full mstatus write. If FS originally off, clear only FS bits after return. If previously active, restore caller FCSR and leave FS Dirty (conservative). Body adheres to ilp32f callee-saved FP ABI. No floating arguments/returns across the gate. Gate uses 16 bytes of ABI-aligned stack, preserves integer return and argument registers, no allocation. Frame/pack fail closed if FS cannot be set. Initialization also gated; the pre-open probe rejects unsupported FPU before initialization.
- Probe before MP3 open executes FSW/FLW, FADD and a nested active-FS call with FCSR=0x65 and fs0 sentinel. Checks return FS ownership and MIE. A failed probe rejects source open, no playback starts. This is a runtime test to be executed on board, not a claimed test result.
- Existing trap_s31.S unchanged: FS nonzero => save all 32 F registers + FCSR; restore selected frame before mret. Existing context-switch code unchanged. No global FPU enable or changes to PCM DMA, SD, clocks, UI, FLAC or WAV algorithms. Gate cannot correct an unrelated ISA/config/stack fault. Actual FPU interrupts and decoder latency still need board testing.

## Expected hardware checks (not observed)
```
MYYK 0.12.2.1 S31 MP3 scoped FPU gate RF off
MYYK MP3 BUILD=ON BACKEND=MINIMP3 PCM_BITS=24 GAPLESS=OFF
MYYK MP3 FPU GATE RESULT=PASS CORE=0 FS_BEFORE=0 FS_AFTER=0 MIE_BEFORE=1 MIE_AFTER=1 FSW_TEST=1 MODE=SCOPED_TRAP_SAVE
MYYK MP3 START NAME=MYYPLAY.MP3 RATE=48000 BITS=24 CH=2 FRAMES=145152 ANALOG_REQUEST=0 MODE=SOURCE_PCM
MYYK MP3 RESULT=PASS REASON=EOF ... FRAMES=145152 RETIRED=145152 ... CRC_ERR=0 UNDERRUN=0 IRQ_FAULT=0 ... RESTORE_48=1 ... WIRE=UNVERIFIED
MYYK MP3 INTEGRITY MPEG_FRAMES=126 GAPLESS=OFF SOURCE_CRC=UNAVAILABLE PCM_BITS=24
```
FS and MIE entry values depend on root state. If FS initially active, it remains active (Dirty allowed); MIE must be unchanged. Continue to use the same 48k VBR fixture. If another fatal occurs, capture new PC, val, mcause and mstatus (debugger if available), addr2line, objdump, stack highwater. Do not compare lossy MP3 CRC against WAV or FLAC. Hardware FPU test and full MP3 EOF are separate requirements.

## Boundaries
No actual minimp3 dependency or full S31 SDK in this container. RV32 Clang/LLD partial link with declaration-level stub is not an actual minimp3 compile or S31 firmware link. Prior user successfully linked actual dependency, which the overlay preserves. No hardware execution or analog output. Still MPEG-1 Layer III only, original 32/44.1/48 kHz; no gapless, no actual UI changes, no FreeRTOS. See README_0.12.2.md for prior integration limitations.
