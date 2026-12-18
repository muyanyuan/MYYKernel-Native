# MYYKernel Native 0.15.4 — native PCM32 and mapped high-rate WAV

## Frozen baseline

Base: 0.15.3 source archive. User's device log confirms 384000 Hz / 24-bit / stereo / 62 seconds: 23,808,000 decoded, produced and retired frames, DATA_CRC=2fa36385, SLOT_CRC=a9d673b1, zero underrun, CRC and IRQ faults, MIN_AHEAD=21, DMA_HZ=383999. 8718 asynchronous reads completed with zero errors and cache waits. Core1 59-second qualification passed, DMA_DELTA=88425, REAPED=1. These are **0.15.3** device measurements, not 0.15.4 measurements.

## Changes

- RIFF integer PCM and WAVE_FORMAT_EXTENSIBLE with matching valid/container bit depth now accept 32-bit samples. Signed values are transferred as their unchanged unsigned bit patterns into the 32-bit I2S slots. Mono duplicates its channel; no gain, dithering, resampling, rounding, or low-byte truncation. Existing 16/24-bit packing remains separate. Float PCM, mismatched valid bits (e.g. 24-in-32), RF64 and unqualified layouts remain unsupported.
- WAV raw PCM and successor raw buffers each grow from 1536 to 2048 bytes. The 32 x 256 frame SRAM DMA pool, 8 x 16 KiB high-rate input windows, I2S ISR, SDHOST driver, DAC, PPA and Core1 lifecycle implementation remain unchanged. The fixed FAT map contains 128 x 12-byte run entries plus owner/count bookkeeping.
- High-rate (352800/384000 Hz) digital WAV can use either an exFAT contiguous extent or a generation-bound run table derived from FAT32 or chained exFAT. Idle-only preflight walks the clusters needed to cover valid file bytes, checks bounds, early EOC, overlap/repeated clusters, and caps at 128 runs and 262144 clusters. A single physical run may contain many adjacent clusters. No FAT or synchronous data reads in the active high-rate cache-only path. Map and windows invalidated on storage reset; stale handles rejected. A seek preflights the map and pre-fills the new logical horizon with DMA stopped. The old contiguous planner is retained.
- Mapped planner walks up to eight distinct physical cache lines in logical file order, retaining unconsumed windows. The ready/read functions handle nonadjacent physical runs in one PCM block and do not change the cursor or destination on a cache miss. Only one asynchronous physical request can be in flight.
- If high-rate digital mapping or async availability fails, start is refused explicitly instead of falling back to blocking I/O. Heavy fragmentation may still cause short reserve/underrun, so this is a bounded qualification path, not universal fragmented-file throughput assurance. 32-bit analog playback is refused even if analog options are enabled; existing analog high-rate protection stays unchanged. FLAC high-rate/32-bit decoding, physical I2S capture, analog output and power qualification remain future work.

## Device test instructions

Use the same DIGITAL384 build as 0.15.3: `MYY_SOURCE_ANALOG=OFF`, `MYY_SOURCE_ANALOG_HIGH=OFF`, `MYY_PERSIST_FLASH=OFF`, `MYY_SD_ASYNC_PROBE=ON`, `MYY_SD_ASYNC_PLAY=ON`. Keep existing normal player, MP3, Gapless and continuous-format switches. PLAYER remains analog ON, high analog OFF, persistence ON; PCM32 not authorized for analog mode. No new build flags. Flash only app partition at 0x10000; no full erase and do not overwrite myy_store. The guarded partition map is unchanged.

1. Confirm banner `MYYK 0.15.4 S31 PCM32 and mapped high-rate WAV qualification RF off` and startup self-tests.
2. Generate a short deterministic 32-bit test (Python 3, PC or Termux):

   ```sh
   python tools/make_hires_stress_wav.py --bits 32 --rate 384000 --seconds 5
   ```

   1,920,000 stereo frames, 15,360,000 PCM bytes, `DATA_CRC=2b6f70a9 SLOT_CRC=2b6f70a9`. The low eight bits are deliberately nonzero. This is not a listening test. Use a contiguous file first; map log `RESULT=0 RUNS=0 MODE=CONTIGUOUS`, pipeline `ENABLED=1 ... MODE=CONTIGUOUS_DIGITAL`. On natural EOF expect `BITS=32`, all frames produced/retired, zero faults, `CACHE_ONLY=1`. Short Core1 qualification can be SKIP.
3. If short test passes, generate long file:

   ```sh
   python tools/make_hires_stress_wav.py --bits 32 --rate 384000 --seconds 62
   ```

   23,808,000 stereo frames, 190,464,000 PCM bytes, `DATA_CRC=ad138fe4 SLOT_CRC=ad138fe4`. Reboot before the first 384 kHz file and capture >=75 seconds. Same integrity requirements; Core1 target PASS with DMA_DELTA>=87000 and REAPED=1. 32-bit stereo has 3.072 MB/s input demand vs 2.304 MB/s for 24-bit (33.3% higher); real card bandwidth is unqualified at this new format. Report `MAX_TOTAL_US`, `CACHE_WAITS`, `MIN_AHEAD` and producer/poll times even on failure.
4. Test a naturally fragmented FAT32 or chained exFAT copy on a backed-up test card. `HIRES MAP RESULT=0 RUNS>0 MODE=FAT_RUNS` and `HIRES PIPE ... MODE=FAT_RUNS_DIGITAL` distinguish this path. No card formatting or deleting existing files is required. Mapping cap or errors result in explicit failure; do not count fallback or partial playback as success. Test 24-bit first and then 32-bit; inspect exact CRC and all retired frames. For an interrupted seek, the output CRC applies to the suffix rather than the entire track. Check seek/pause/resume on separate runs.
5. Repeat original 24-bit 352.8/384 kHz files and normal PLAYER operation. The original 62s 24-bit stress generator defaults and expected CRC are preserved.

## Verification performed here

- `tests/check_pcm32_mapped.sh`: actual parser, source and storage planner with synthetic FAT mappings and asynchronous schedule (3.5 ms per transfer, one 20 ms outlier), complete 1,920,013 frames each; 32-bit contiguous exFAT, 32-bit 28-run exFAT, 24-bit 21-run FAT32; exact PCM/slots, zero synchronous demand reads; seek, cache-miss atomicity, stale handle, capacity/cycle/early EOC rejection. The mounted-volume fixtures are synthetic; real FAT fragmentation timings are not established.
- Existing 24-bit original 5s files and 60s+13 frame host pipeline regression passed; 108 PCM parser/packer combinations; extracted actual publisher with 24 and 32-bit pause, resume, ring wrap, seek suffix and CRC; storage coordinator, long MP3 Gapless, storage ABI, stream/DAC compile, source restart and resident preempt compile passed. These are selected tests, not every historical test. See `evidence_0.15.4` for exact output.
- The 32-bit test WAVs were generated and independently re-read with `tools/check_wav_pcm.py`, yielding both expected CRCs. WAVs themselves are not bundled to keep the source package small; JSON manifests are included.
- Actual ESP-IDF 6.1.1 / GCC 15.2.0 incremental builds both passed: DIGITAL384 458256 bytes, PLAYER 476176 bytes. Both image checksums and validation hashes are valid. PLAYER persistence static audit passed, and partition table SHA256 equals previous baseline `02b6d2b3257001da7886a312e91190a82892817847a5c7e1fb95e1b6e661070d`. Builds used previous local directory name 0.15.2 with exact current firmware sources (kernel/ports directory comparison identical). Source archive includes no firmware binary. No 0.15.4 physical-device test has been performed here.
