# MYYKernel Native 0.11.0.2 — Service gate recovery, SDHOST unchanged

## Observed failure
Two resets of 0.11.0.1 halted BEFORE `resident_core0_entry` (before SDHOST test). First: core0 iteration 103 step 5 peer abort, core1 iteration 103 step 2 timeout, shared_count=206. Second: core0 iteration 141 step 2 peer abort, core1 iteration 141 step 1 timeout, shared_count=282. Approximately five million retries on both runs. No new card read was attempted; there is no evidence that PIO/IDMAC changed the card or caused the service failure. Firmware layout/timing or hardware synchronization behavior are hypotheses, not proven root causes. Prior 0.11.0 service gate passed on hardware.

## Changes
- Keep all 256 operations per core and all original queue, semaphore, recursive mutex, event, SRAM/PSRAM allocation, payload and cooperative task checks. No bypass, reset/retry of a failed shared arena, or forced PASS. On failure halt and retain diagnostics.
- Default `ns_lock_try` and release use one atomic exchange each, with acquire-release and release semantics respectively. Remove separate relaxed load rejection from default. `ns_sem` now has a short nonblocking lock; read/modify/write count under that gate, release before returning, full/empty/busy return NS_AGAIN. The count stays atomic for diagnostics. No internal spin or LR/SC CAS in default service_sync. The prior strong-CAS path is selectable only for A/B diagnostics (`-DMYY_SERVICE_LEGACY_ATOMICS=ON`). This changes generic foreground synchronization primitives; the separate ISR count/SPSC APIs are unchanged. No claim of a hardware erratum or verified correction.
- Isolate queue objects, queue buffers, semaphore objects, mutex, event, shared count and per-hart diagnostics on 64-byte boundaries (layout mitigation, not hardware cache-line claim). Per-hart counters for successful TX/RX/GIVE/TAKE/ALLOC/FREE.
- Boot-only asymmetric backoff 1–5 us on repeated retries at the same operation. 2 s per-operation stall limit plus 8 s total per-hart limit at assumed 320 MHz, unsigned cycle arithmetic tolerates one wrap. Core0 watchdog feed only on progress, no timeout extension on stalled operation. Core1 halts if its service test fails or startup gate never arrives. No changes to scheduler timeslice or audio service delays.
- Strict final check after both done publications: both PASS, each count 256, mutex shared count 512, queues/sem counts empty, all gate/owner/depth/event fields idle, both arenas fully free, no allocation errors or bad frees. Only reset runtime peak after pass. Print diagnostics after both retired; no unsynchronized inspection of live non-atomic fields. If peer retirement times out, halt without inspecting the peer's mutable state.
- No changes to the SDHOST protocol, PIO or IDMAC, clocks, descriptors, read-only guards, audio/DAC/PCM, trap/PIE assembly, UI or wireless source. Their behavior still needs hardware regression because service_sync is a shared dependency.

## Build and test
Import complete project in MYY Bin Builder; retain default options and keep the TF card inserted. Clean/rebuild if old objects were cached because internal ns_sem and ns_probe structures changed. Expected startup:
```
MYYK 0.11.0.2 S31 service gate recovery and SDHOST diagnostics RF off
MYYK SERVICE ATOMICS MODE=AMO_PAIR_SEM_GATE
MYYK SERVICE CONFIG ISOLATION=64 BACKOFF=1_5US STALL_MS=2000 TOTAL_MS=8000 ...
MYYK SERVICE PROBE RESULT=PASS C0=1 C1=1 ERR0=0 ERR1=0 OPS_PER_CORE=256 MUTEX_COUNT=512 ...
MYYK SERVICE PROGRESS CORE=0 TX=256 RX=256 GIVE=256 TAKE=256 ALLOC=256 FREE=256
MYYK SERVICE PROGRESS CORE=1 TX=256 RX=256 GIVE=256 TAKE=256 ALLOC=256 FREE=256
MYYK SERVICE STATE CORE=0 Q_GATE=0 Q_COUNT=0 Q_HEAD=0 SEM=0 SEM_GATE=0 ARENA_GATE=0 ARENA_USED=0 ARENA_LIVE=0
MYYK SERVICE STATE CORE=1 Q_GATE=0 Q_COUNT=0 Q_HEAD=0 SEM=0 SEM_GATE=0 ARENA_GATE=0 ARENA_USED=0 ARENA_LIVE=0
MYYK SERVICE SHARED MUTEX_GATE=0 OWNER=0 DEPTH=0 EVENT_GATE=0 EVENT_BITS=00000000 CLEAN=1
```
Q_HEAD wraps to 0 on 256 successful receives in an 8-entry queue; only count and gate matter to final cleanliness. SERVICE STATE queue/sem index is the producer's index (not current consumer); arena index 0=SRAM, 1=PSRAM. SERVICE PROGRESS counts operations completed by the listed core.

If it still fails, send SERVICE ATOMICS, CONFIG, RESULT, DETAIL, PROGRESS, STATE, SHARED lines; do not disable SERVICE_PROBE. The legacy atomics option is an A/B comparison, not a proven fix. Repeat resets if stable; if gate passes, send all SD BACKEND/SD DATA DIAG/SD PROBE lines as in README_0.11.0.1.md. Do not format or write the card. If SD stage itself hangs, the existing SD-only build options remain available.

## Validation limits
Host tests and RV32 clang object/assembly tests only; no full S31 SDK/target link or hardware execution here. Actual S31 compiler instruction generation, shared-bus behavior and boot timing require testing. See TEST_RESULTS_0.11.0.2.txt. No claim that a particular lock instruction caused the failures or that SD read works.
