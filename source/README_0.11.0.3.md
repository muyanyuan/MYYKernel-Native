# MYYKernel Native 0.11.0.3 — SDHOST completion and verified read recovery

Based on real S31 0.11.0.2 logs: service gate PASS (512 mutex operations; both queues, semaphores, Arena and event state clean), SDXC initialization PASS, both CMD17 engines report CD+DTO+RXDR without raw error. PIO 128 attempted loads left FIFO_COUNT=128 / TBBCNT=0. IDMAC closed OWN, reported both counters 512 and FIFO empty, but IDSTS=0. Neither backend passed prior qualification. BUFADDR readback equaled the descriptor address, not the declared bounce address; actual RAM payload correctness remains unproven.

Changes:
- IDMAC: enable IDINTEN RI, FBE, DU, CES, NIS and AIS (0x336) after reset, before launch. CTRL global interrupt enable stays off; no CPU ISR registered. Verify mask readback. Accept RI or an idle-polled completion only with CD+DTO, returned OWN, no descriptor error, intact descriptor size/buffer/next, IDMAC FSM idle, both data busy bits clear, FIFO empty/count zero, both transfer byte counters 512, no raw or DMA error. Recheck error bits before reset/copy. The latter is a boot-only polling candidate, not proof of interrupt operation.
- Complementary prefill (0xA5 / 0x5A on consecutive reads), then two same-LBA reads and full byte comparison in sd_read_pair. Detect unchanged or partially unchanged payloads even if the transfer metadata indicates success. Three positions (first/middle/last), six reads per backend, same as previous release. A repeat check alone cannot exclude systematic misaddressing; PIO/IDMAC CRC comparison when both pass is still required for full PASS. Never use a failed pair as filesystem data.
- PIO: official SDK BUFFIFO offset is 0x200, unchanged; explicit volatile 32-bit read with fences, RXDR mask while global IRQ disabled. Drain only after CD+DTO, when full 128-word sector is buffered as observed on this card. For each load, wait up to 100 microsecond polling steps for exactly one FIFO location to disappear; count only confirmed pops. Require FIFO empty and exact counters before success. This is a diagnostic path restricted to a FIFO holding 512 bytes, not a general PIO streaming implementation. The real reason why previous FIFO accesses failed remains unknown.
- Preserve prior SD data snapshots and add completion mode, mask readback, descriptor words 1–3, PIO before/after, prefill, counts of RI/idle/confirmed PIO reads. Masks cleared before shutdown/reset. No new write commands. No changes to bus width, board clock, power or GPIO.
- Service sync/gate, audio, UI, kernel thread and wireless code unchanged, except version banner.

## Build and expected output
Use MYY Bin Builder with full ZIP. Keep the same card inserted and backed up. Default two read backends; `-DMYY_SD_IDMAC_PROBE=OFF` only PIO, `-DMYY_SD_PROBE=OFF` disables boot storage probe. No format or writes. Check:
```
MYYK 0.11.0.3 S31 SDHOST completion and verified read recovery RF off
MYYK SERVICE PROBE RESULT=PASS ... MUTEX_COUNT=512 ...
MYYK SERVICE SHARED ... CLEAN=1
MYYK SD READ BACKEND=IDMAC LBA=... CRC32=... REPEAT=... MATCH=1 ...
MYYK SD BACKEND=IDMAC RESULT=PASS ... READS=6 STOP=1 WRITE=0
MYYK SD COMPLETION BACKEND=IDMAC MODE=RI|IDLE_POLL IDINTEN=00000336 ... RI_READS=... POLL_READS=...
MYYK SD COMPLETION BACKEND=PIO MODE=FIFO|NONE ... PIO_BEFORE=... PIO_AFTER=... PIO_CONFIRMED=...
MYYK SD PROBE RESULT=PASS|PARTIAL|FAIL PIO=... IDMAC=... CROSS_CRC=... ...
```
`RI_READS+POLL_READS=6` is expected for successful IDMAC; `MODE` describes last transfer. PIO success requires 128 confirmed words per read, six reads total. DMA-only PASS yields overall PARTIAL and CROSS_CRC=UNVERIFIED, not a qualified PIO or interrupt mode. If PIO fails after no pop, PIO_BEFORE/AFTER=128/128 and PIO_WORDS=0 distinguish it from actual reads. If payload mismatches, ERR=7 and MATCH=0. Continue existing full audio and concurrency checks.

## Tests and limits
Host regression and RV32 portable SD objects compiled; see TEST_RESULTS_0.11.0.3.txt. No full S31 SDK in this environment, no real hardware or target firmware link; sd_probe.c hardware register assertions need actual SDK build. No sustained file read, filesystem mount, high-speed DMA or audio playback from TF yet. Do not infer SD media write support. Official S31 SDK header reference: https://raw.githubusercontent.com/espressif/esp-idf/c43d665a/components/soc/esp32s31/register/soc/sdmmc_reg.h (IDSTS, IDINTEN, STATUS, TCBCNT, TBBCNT, BUFFIFO).
