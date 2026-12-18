# MYYKernel Native 0.10 — Native Resident Service Scheduler (safe-point stage)

Baseline: exact MYYKernel Native 0.09.7 source. User's S31 device report: all 9 digital rate cases PASS, CRC_ERR=0, UNDERRUN=0, SRAM_ERR=0, HUNG=0, EMPTY=0, FAULT=0, MAX_PENDING=1, VERIFIED==BLOCKS. At 384 kHz/60s: 90001 blocks, maximum ISR 538 cycles, ISR 2 permille, minimum prepared reserve 20/24. Aggregate UI: 597 render completions, 130 automatic transitions, 5 touch events, 0 key events, TE miss/late/overrun all zero. These are BASELINE results, not 0.10 hardware results.

## What changed

- New `kernel/resident.h`: owner-hart service scheduler, fixed task registry (up to eight per hart), priority selection, round-robin equal-priority tie breaking, coalescing event posts, safe-point higher-priority dispatch, per-task run/failure/queue-wait/gap/wall-cycle accounting. Failed callback is disabled; no arbitrary thread migration or allocation.
- `ports/s31/amoled_probe.c`: Core0 registers AUDIO (priority 0) and UI (priority 1); posts both each iteration, dispatches AUDIO first, then UI. Three remaining prior audio poll sites become explicit higher-priority checkpoints. UI persistent state is held in static context rather than an endless function's local state. Core1 registers RENDER and posts it when the existing acquire/release scene mailbox or panel request is ready. Display/panel work remains exclusively on Core1. The original 500us active-stream / 2ms animation / 10ms idle delay and Core1 100us idle delay are preserved. There is no new timer or interrupt setup. Existing audio ISR remains outside scheduler; no changes to DMA, I2S, DAC, PPA, TE, touch driver or startup regression.
- Core0 and Core1 task stats printed during the existing non-stream periodic log. The Core1 stats are copied via atomics, not read directly from its private task registry. Render failure follows existing mailbox failure path; Core0 dispatcher failure cancels the stream and stops UI loop.

## Build and hardware acceptance

Use full ZIP in MYY Bin Builder, project `ports/s31/idf_probe`; ESP32-S31 / existing ESP-IDF 6.1. Keep `MYY_PCM_INJECT_STARVE=OFF`, `MYY_AUDIO_LONG_SOAK=OFF` and automatic UI stress enabled for first test. No headphones during digital testing. Boot must reach original PSRAM+IPI PASS and new:

```
MYYK 0.10 S31 Native Resident Service Scheduler + queued EOF IRQ
MYYK RESIDENT READY CORE0=AUDIO,UI CORE1=RENDER MODE=SAFE_POINT
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
MYYK RESIDENT CORE0 AUDIO_RUN=... UI_RUN=... CHECKPOINT=... AUDIO_MAX_GAP=... AUDIO_MAX_WALL=... UI_MAX_WALL=... FAIL=0
MYYK RESIDENT CORE1 RENDER_RUN=... MAX_WALL=... FAIL=0
```

These are expected log formats only. AUDIO_RUN should be about four times UI_RUN and CHECKPOINT about three times UI_RUN (log occurs inside UI before its completion count increments). RENDER_RUN includes panel jobs as well as scenes; compare to existing issued/completed counts, allowing in-flight work. Task counters must continue increasing after suite and during app transitions. Scheduler wall-cycle metrics include nested work, IRQ, idle gaps (for GAP), rate transitions and manual tone; they are not exclusive CPU time or guaranteed deadlines. Do not compare AUDIO_MAX_WALL directly to ISR cycle count. Check original PCM `CRC_ERR=0`, `UNDERRUN=0`, `VERIFIED==BLOCKS`, `FAULT=0`, `SRAM_ERR=0`, `HUNG=0`, `RESTORE_48=1`; compare 384kHz MIN_AHEAD and IRQ statistics against 0.09.7. Exercise touch, automatic UI, physical keys, screen sleep/wake and confirm audio regression still passes. If fails, keep original 0.09.7 and report entire boot/stream logs.

Optional after normal PASS: `idf.py -DMYY_AUDIO_LONG_SOAK=ON -DMYY_PCM_INJECT_STARVE=OFF build` (separate 300s additional case, EXPECT=3ff); separate starvation test `idf.py -DMYY_AUDIO_LONG_SOAK=OFF -DMYY_PCM_INJECT_STARVE=ON build` (expected deliberate FAULT=7, UNDERRUN=1, FAIL; no analog arm). Rebuild normal afterward. Existing manually confirmed low-level tone remains unchanged; still dummy-load bench test only, physical output not established.

## Test scope and limits

Run `sh tests/run.sh`. Host tests exercise 100000 service cycles, priority, nested higher-priority checkpoints, event coalescing, fairness, failure isolation, cycle wrap, separate owner instances and capacity. Actual S31 service-layer source suffix syntax checked in both desktop modes with portable model headers and hardware declarations (not full hardware compilation). Existing host regression and QEMU-virt RV32 ELF compile/link retained; QEMU execution only if installed. No full S31 SDK/board in current environment. Full build, actual cycle costs, SRAM/link map, and device results remain unverified.

This is the first resident kernel integration, not full preemptive SMP. Startup `nk_sched` still runs its original bounded timer test; runtime `nr_sched` is run-to-completion with explicit checkpoints and independent core affinity. No arbitrary context switch, FPU/SIMD context management, tickless WFI, IPI-driven runtime wake, task migration, mutex priority inheritance, or hard budget enforcement yet. The panel/PMU/DAC blocking transactions deliberately keep their prior ownership and timing. Next stage: hardware timer and context-switch ABI validation in isolation (including FPU and any vendor extension state), then migrate services one by one, maintaining digital audio regression. Do not claim wire Bit-perfect or physical analog output from SRAM CRC or control logs.
