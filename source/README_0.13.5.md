# MYYKernel Native 0.13.5 — independent MP3 prefix qualification

Base: 0.13.4, whose PPA, SD boot qualification, 718-track flash catalog restore and UI startup passed on the device. Runtime SD recovery and sustained playback of that base were not demonstrated by those startup logs.

## Implementation

* Add a separate minimp3 decoder state, sample plane and compressed-frame copy. The foreground current decoder and its unread samples are never modified during speculative decode. Additional arrays occupy about 18.3 KiB external RAM, not the SRAM PCM DMA pool. The existing FPU entry gate also covers speculative decoding.
* Existing next-track locator and read-ahead path feed this cache-only predecoder. Require the existing qualified async gate and full 32/32 PCM pool, at most one attempt each 250 ms, <=48 kHz. Open a temporary generation-checked handle, read from resident cache only, close on every path. A cache miss or unsupported/large ID3 tag prefix is a normal fallback, not a playback/storage fault. No extra synchronous SD read. No predecoder runs in IRQ or on Core1.
* One first MPEG-1 Layer III frame (1152 PCM frames) is decoded, not an entire next song. At the next reset decoder's first ordinary decode, compare all compressed bytes plus frame metadata; only an exact match may copy the saved decoder and sample state. A mismatch or preroll discards the speculative result and runs the original decode. Current-track sample order and 24-bit packing remain unchanged. Track start still verifies its headers and reads its real encoded frame; do not infer zero switching latency from a prime hit.
* Logs: `MYYK NEXT MP3 PRIME RESULT=PASS FRAMES=1152 US=... CACHE_ONLY=1` during active playback; `MYYK NEXT MP3 PRIME REUSED=0/1 SCOPE=SOURCE FRAME_MATCH=EXACT` at source finish. A zero is a normal miss; the path is optional and opportunistic.
* No change to I2S EOF ISR, DAC safe start/stop, high-rate authorization, PPA, persistence or partition table. The new image layout and speculative execution time still require device testing. No continuous I2S handoff, encoder delay/padding trimming, FLAC predecoder or full-track PCM preload in this version.

## Build

Import complete ZIP. Clean previous build / CMake cache, retain ESP-IDF 6.1.1 and GCC 15.2.0. Flags:
```
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_MP3_NEXT_PRIME=ON
-DMYY_SOURCE_ANALOG=ON
-DMYY_SOURCE_ANALOG_HIGH=OFF
-DMYY_PERSIST_FLASH=ON
-DMYY_SD_ASYNC_PROBE=ON
-DMYY_SD_ASYNC_PLAY=ON
```
If investigating runtime starvation or a boot regression, use `-DMYY_MP3_NEXT_PRIME=OFF` for an A/B comparison; the rest of the adaptive read-ahead engine stays enabled. Rebuild and flash APP at 0x10000, keep bootloader/partition table and `myy_store` at 0x310000, no full erase. Use dummy load/low volume for new firmware tests.

## Device acceptance

1. Confirm startup banner, PPA FILL/SRM/BLEND, SD ASYNC QUAL, 718-track library load and UI ALIVE. New memory placement means prior PPA hardware PASS does not prove this build passes.
2. Play two consecutive locally supported MP3 tracks to natural EOF; wait for PRIME PASS, then check REUSED=1 at the end of the second track if prime was admitted and matched. Compare next, previous, random selection, pause/resume, seeking, and repeated playback with prime OFF/ON. Cache misses can legitimately result in REUSED=0.
3. Retain `SOURCE PERF`, `SD ASYNC PLAY PERF`, `CRC_ERR`, `UNDERRUN`, `IRQ_FAULT`, `MAX_POLL_GAP_US`, `MAX_PRODUCER_US` and `NEXT MP3 PRIME ... US` logs. No measured timing or gapless claim until device results arrive.
