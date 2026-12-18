# MYYKernel Native 0.10.6.4 — Wireless resource bridge (RF OFF)

Baseline: hardware-qualified 0.10.6.3.3. No change to audio, PCM, DAC, UI, PIE, I2C, trap assembly or timer scheduler. This release is an RF-off resource bridge, not a working Wi-Fi/Bluetooth driver or complete OSI implementation.

## Build and hardware smoke
Import this full source ZIP in MYY Bin Builder with the same ESP-IDF v6.1 S31 toolchain as before. The default build additionally checks 22 callback signatures and the OSI v9 constants using the local `esp_private/wifi_os_adapter.h`, with no `esp_wifi` component dependency added. No `g_wifi_osi_funcs` definition is supplied by MYY; no RF libraries are added by this release. If the installed SDK differs, keep the compiler diagnostic; `-DMYY_WIFI_OSI_CONTRACT=OFF` disables only the header check. `-DMYY_WIRELESS_RESOURCE_PROBE=OFF` disables the new root smoke, not the older service integrity gate.

Expected new output (NOT a measured result):

```
MYYK 0.10.6.4 S31 native wireless resource bridge RF off
MYYK WIRELESS RESOURCE RESULT=PASS ERR=0 SRAM_USED=0 LIVE=0 SCOPE=ROOT_SMOKE RF=OFF VENDOR_LINK=OFF
```

The smoke is called on the Core0 service stack after the shared arena gate and before UI/audio. It uses zero-time root operations, not actual wireless threads. A failed smoke halts to preserve the arena. ERR 1=root/time conversion; 2=create; 3=semaphore; 4=recursive mutex; 5=queue; 6=allocation/zero; 7=reclaim; 8=stale handle. SRAM_USED and LIVE must be zero. If the shared service gate was explicitly disabled the smoke is skipped. Existing 59s Core1 concurrent workload and 60s digital audio suite remain enabled; all previous tests should still pass.

## Native resource bridge
`kernel/wireless_abi.{h,c}`: caller-owned, one owner hart and its scheduler. Root-only create/delete and allocation/free; blocking waits inside managed native threads. No migration, cross-hart object sharing, ISR access, asynchronous thread deletion, or TLS. Eight generation-tagged synchronization objects, eight tracked heap allocations, queue max 64 entries / 256 bytes per item / 4096 bytes total. Internal SRAM network quota remains 32 KiB, shared with network stacks; no DMA capability inferred. Task create/reap delegates to managed stack API; priorities 0..15 (higher vendor value -> lower native value), >=4096 B aligned stacks. Reap refuses a thread owning a bridge mutex. Root deletes objects/free heap only when all threads are reaped. Allocator must honor take/put contract; no use-after-free allowed for raw heap pointers, no arbitrary pointer ownership. No priority inheritance. Tick convention in bridge is 1 ms, finite conversion in 64-bit, UINT32_MAX maps to infinite wait; vendor tick configuration and signed return conversion must be reviewed before real OSI binding. Callers may not bypass lifecycle with direct native reap/reset. On RF-off bridge self-test failure do not continue wireless init.

| Resource | Status |
|---|---|
| sem, mutex, queue, managed tasks, root heap | native bridge implemented; host test, target root smoke pending |
| Wi-Fi OSI callback prototypes | compile-only SDK check, not bound to real driver |
| event group, timer callbacks, per-thread sem, interrupt routing, ISR queue with actual Wi-Fi semantics | pending |
| heap realloc/calloc, thread-context malloc/free, DMA allocation, priority inheritance | pending |
| NVS, entropy, clock, PHY, RF calibration, coexistence, BT controller, networking | pending |

## Local SDK evidence (required next)
Run from project root with the same target toolchain on PATH:

```
python tools/audit_wireless.py "$IDF_PATH" --out wireless_audit.txt
```

Windows PowerShell: `python tools/audit_wireless.py "$env:IDF_PATH" --nm riscv32-esp-elf-nm.exe --out wireless_audit.txt`.
Optional `--elf path/to/myy_s31_native_probe.elf` adds global FreeRTOS-name candidates and unresolved global symbols for that ELF. `--nm` accepts a full executable path if needed. Send the generated text; it includes SDK commit, header and archive SHA256, source OSI slots, per-archive undefined symbols, archive-union external symbols, weak references and candidate RTOS dependencies. It does not include absolute SDK path by default. Archive union includes unused members and optional variants; a zero candidate count is not proof of no RTOS code. Missing components must be reviewed. An audit is not a link test. Actual SDK archives and complete link map were not available in the development environment. Do not enable radio or fabricate callbacks returning success.

Official reference (same SDK revision):
- https://github.com/espressif/esp-idf/blob/c43d665a/components/esp_wifi/esp32s31/esp_adapter.c
- https://github.com/espressif/esp-idf/blob/c43d665a/components/esp_wifi/include/esp_private/wifi_os_adapter.h

## Tests
`sh tests/run.sh` completed exit 0; `python3 tests/check_pie_build_flags.py` completed exit 0. Includes 100 resource smoke cycles, host stackful priority/blocking/timeout/cleanup, stale handles, quota, RV32 bridge object compilation, synthetic archive audit, synthetic v9 signature compile and negative checks. Full S31 build, actual vendor header compilation, real RF archive link and hardware execution not performed here. See TEST_RESULTS_0.10.6.4.txt. QEMU execution skipped if not installed.
