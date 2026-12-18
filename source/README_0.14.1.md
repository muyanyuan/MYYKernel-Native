# 0.14.1 — guarded continuous MP3

Base: 0.14.0, whose boot was verified on the device. This release connects
same-spec MPEG-1 Layer III raw PCM to the existing one-boundary continuous
foreground producer. It is not full MP3 Gapless: encoder delay and padding
remain when trim is OFF. No physical output or real-time margins measured.

## Scope and safety

- Normal analog playback, 32/44.1/48 kHz, PCM24, matching channels/rate, ORDER
  or LOOP, different successor, maximum one transition per session. WAV
  continuous remains unchanged. FLAC, random order, repeat-one, manual
  skips and incompatible/missing candidates retain normal restart.
- The existing four-frame independent predecoder records the first physical
  MP3 frame offset. At full PCM reserve, cache-only preparation requires at
  least two validated consecutive predecoded MPEG frames, validates the
  successor identity and re-reads its exact first compressed frame, compares
  the entire frame against the prime slot, and packs up to 256 PCM samples.
  No speculative physical read, no new dynamic allocation. A provisional
  duration based on the staged prefix is corrected by the existing EOF/index
  path; no new full index scan at handoff. Source data remains read-only.
- On old EOF, recheck successor identity, prime availability and first-frame
  match. Open the new handle, adopt the first verified MP3 decoder state via
  the existing FPU gate, seed the sparse index with the first frame, transfer
  source ownership, and use the existing cross-track span/PCM CRC path.
  The remaining predecoded frames can be adopted using exact frame matching.
  No change to I2S/DAC registers, interrupts, or PCM values. If a candidate
  fails preparation or commit, the exhausted old source finishes normally.
  A later storage/decoder fault follows existing protected shutdown.
- The UI changes only on the DMA block-complete boundary, not a DAC wire
  timestamp. Pending manual stop/seek/mode requests retain existing behavior.
  No new flash format or partition, no high-rate change. An unavailable or
  evicted first-frame cache can prevent continuous handoff; ordinary playback
  is still supported. FPU/PSRAM/SD physical timing remains unqualified.

## Build

ESP-IDF 6.1.1 / GCC 15.2.0. Use the normal player flags in README.md.
Explicitly set `-DMYY_WAV_CONTINUOUS=ON -DMYY_MP3_CONTINUOUS=ON
-DMYY_MP3_NEXT_PRIME=ON -DMYY_MP3_GAPLESS_TRIM=OFF`. MP3 continuous is
allowed only when normal player, MP3 player, WAV continuous, MP3 prime and
trim-OFF prerequisites are met. Set MP3_CONTINUOUS=OFF to disable MP3 only.
WAV_CONTINUOUS=OFF disables both. Trim-ON disables MP3 continuous. Both
MP3 ON and OFF (trim OFF) builds linked successfully. No new dependencies.

## Hardware test

Keep HIGH=OFF, use low volume or dummy load. Place two 32/44.1/48 kHz same-rate
and same-channel MPEG-1 MP3 files adjacent in actual catalog order. Choose
ORDER or LOOP and play the first track for several seconds, allowing prefix
preparation. Do not press NEXT. Expected patterns (not device results):

```
MYYK 0.14.1 S31 guarded continuous MP3 qualification RF off
MYYK MP3 CONTINUOUS BUILD=ON MODE=ORDER_LOOP MAX_BOUNDARIES=1 CACHE_ONLY=1 TRIM=OFF WIRE=UNVERIFIED
MYYK CROSS MP3 READY INDEX=... RATE=44100 FRAMES=256 CACHE_ONLY=1 TRIM=OFF
MYYK CROSS MP3 DMA BOUNDARY INDEX=... GEN=... I2S_RESTART=0 DAC_RESTART=0 SCOPE=DMA_BLOCK_COMPLETE
MYYK CROSS MP3 ACCOUNT PREV=... CURRENT=... TOTAL=... RETIRED=... RESULT=PASS SCOPE=DMA_CRC_SESSION
```

At natural EOF TOTAL=RETIRED, SOURCE ACCOUNT FAULT=0, CRC_ERR=0, UNDERRUN=0.
The second track ends with the normal teardown. The absence of READY/BOUNDARY
is not proof of a fault: a candidate can be ineligible. The existing
NEXT MP3 PRIME log's CROSS=OFF is preparation-only telemetry, not the
continuous-path enable flag; use CROSS MP3 READY/BOUNDARY for actual handoff.
Record full logs, actual audio and any audible encoder padding. Test WAV,
rate mismatch, pause/seek/manual stop, and normal playback separately.
For true Gapless, verified-count trim integration remains future work.
