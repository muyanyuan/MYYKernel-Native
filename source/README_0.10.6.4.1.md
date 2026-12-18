# MYYKernel Native 0.10.6.4.1 — Wireless OSI subset and extended resources (RF OFF)

Baseline: hardware-verified 0.10.6.4. This build adds native event groups, polled software timers, root-only calloc/realloc and a deliberately incomplete SDK-typed Wi-Fi OSI callback table. It does NOT link the vendor Wi-Fi/BT archives or initialize RF. The original kernel timer, context-switch assembly, DAC, audio, PCM, I2C and UI implementations remain unchanged.

## Build and expected smoke (not hardware measurements)
Import the full ZIP in MYY Bin Builder with the same ESP-IDF v6.1 S31 toolchain. Default `MYY_WIFI_OSI_CONTRACT=ON` compiles against the installed SDK header and enables the partial-table smoke; 40 callback signatures and version/timeout/layout are checked. `MYY_WIFI_OSI_CONTRACT=OFF` skips that table and smoke only. `MYY_WIRELESS_RESOURCE_PROBE=OFF` skips all RF-off resource smokes, not the preceding shared arena gate.

```
MYYK 0.10.6.4.1 S31 wireless OSI subset and extended resources RF off
MYYK WIFI OSI SUBSET RESULT=PASS ERR=0 ABI=9 TABLE_BYTES=... CALLBACKS=25 MAGIC_VALID=0 RF=OFF VENDOR_LINK=OFF
MYYK WIRELESS EXTENDED RESULT=PASS ERR=0 EVENT=ROOT TIMER=VIRTUAL_CLOCK HEAP=ROOT RF=OFF
MYYK WIRELESS RESOURCE RESULT=PASS ERR=0 SRAM_USED=0 LIVE=0 SCOPE=ROOT_SMOKE RF=OFF VENDOR_LINK=OFF
```
Root smoke follows service gate and precedes UI/audio. It uses a controlled virtual clock (not SYSTIMER interrupts). All heap allocations must be returned. Failures halt to preserve arena integrity. Existing 59s concurrent workload and 60s digital-only audio suite remain enabled. The earlier fixed 16 KiB test stacks remain. Root-stack high-water mark may increase because event waiters are inline in the 8-object table; verify resident stack log and ELF. No additional large static buffers.

EXTENDED errors: 1 context/clock, 2 object creation, 3 event operation, 4 software timer, 5 event deletion, 6 calloc, 7 realloc/copy, 8 heap release/collect. OSI SUBSET errors: 1 bind context, 2 unexpectedly populated forbidden slot or valid magic, 3 resource create, 4 sem, 5 mutex, 6 queue, 7 event, 8 time conversion, 9 wrapper operation error. WIRELESS RESOURCE aggregate error: original 1–8; 100+extended error; 200+OSI error; 300 stats/arena not empty; 99 in individual subtest indicates skipped after earlier failure.

## Native resource contracts
- Eight shared object slots (semaphore/mutex/queue/event/timer), eight heap records; 32 KiB network allocation quota. Owner hart only, foreground, no ISR, no cross-hart sharing. Create/delete/heap operations retain the earlier root-only lifecycle. Delete/free/realloc require all tasks reaped; no arbitrary thread cancellation or TLS. Raw heap pointers are not generation handles; callers must not use freed pointers.
- Event groups use 24 user bits, any/all wait, optional clear, and one waiter per local thread per event group. Set snapshots the bits for all matching registered waiters before clearing the union of their masks. Timeout returns current bits; registered delivery may win before the waiter resumes. Native test verifies two stackful waiters receive the same snapshot even when both request clear. This is a scoped native implementation, not complete FreeRTOS semantics under arbitrary contexts.
- Timer create/arm/disarm/next/poll: owner root only, one callback per poll, callbacks must return and may arm/disarm; recursive poll and object deletion during callback rejected. Repeated timers coalesce missed expirations and reschedule from the poll time, not strict phase locking. 64-bit monotonic microseconds, no overflow past sentinel. Not yet wired into permanent resident timer service, no vendor ets_timer_t binding or interrupt timing guarantee.
- calloc detects multiplication overflow; realloc requires nonzero size (use explicit wa_free for zero). Old allocation is retained if allocate/copy/release cannot complete. Failed rollback lease is quarantined in a retired record and may be reclaimed by wa_heap_collect at quiet root. No DMA, cache-off or task-context malloc/free qualification.

## SDK-typed partial table
`ports/s31/wifi_osi_contract.c` uses local wifi_osi_funcs_t (ABI v9). 25 callback fields populated: 4 sem, 5 mutex, 7 queue, 5 event, generic malloc/free, ms-to-ticks and time. Signature checks cover 40 fields including unbound timers and heap families. Root-only smoke attaches one context then detaches it; partial table is private, has invalid magic zero, and never defines g_wifi_osi_funcs. Unsupported fields are NULL. This cannot be passed to the vendor driver. It is not a fully compatible OSI implementation. No vendor-task adapter, per-thread sem, ISR queue, priority inheritance, critical section, entropy, NVS, PHY, coexistence, DMA allocation, or actual vendor timer ABI yet. Time conversion saturates signed finite ms-to-tick at INT32_MAX in the partial wrapper; vendor tick config remains to be qualified. No fake success callbacks.

## Local SDK audit still required for actual library integration
```
python tools/audit_wireless.py "$IDF_PATH" --out wireless_audit.txt
```
Windows PowerShell:
```
python tools/audit_wireless.py "$env:IDF_PATH" --nm riscv32-esp-elf-nm.exe --out wireless_audit.txt
```
Optional `--elf path/to/myy_s31_native_probe.elf --map path/to/myy_s31_native_probe.map` adds global symbols and linker-map archive-name mentions. Report now compares the source initializer to the 25 populated fields and lists UNBOUND fields. These are source unions across conditional branches, not actual configured layout or call coverage. Map mentions may include discarded inputs; archive union includes unused members. Missing archives must be reviewed. No claim of actual link or absence of RTOS from this audit alone. Send the resulting text; actual SDK archives/link map were not supplied here.

References: ESP-IDF c43d665a `components/esp_wifi/include/esp_private/wifi_os_adapter.h` and `components/esp_wifi/esp32s31/esp_adapter.c` (official repository).

## Tests and limits
See TEST_RESULTS_0.10.6.4.1.txt. Host ucontext and synthetic SDK contract fixture, actual RV32 compilation of resource C and partial table against fixture, native model regressions, archive/map fixture tests and CMake generation. Full S31 SDK link and physical execution are not performed in this environment. The new event broadcast, heap failure recovery, timer callbacks and partial-table integration are not yet hardware-qualified. Keep RF disabled.
