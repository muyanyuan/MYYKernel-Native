# MYYKernel Native 0.10.6.2.1 — Core1 PIE cooperative qualification

Stable base: 0.10.6.1.1 (user's hardware logs PASS SERVICE and THREAD suites, audio 9/9). No FreeRTOS is linked by this change. Audio and render code and trap_s31.S remain unchanged.

## Scope
- Core1 only. Two cooperative test threads reuse existing 4 KiB stacks after both ordinary thread suites finish. No migration, no ISR PIE, no forced preemption, no production SIMD dispatch.
- Each slice uses optional `nt_sched.coproc` callback around the existing ABI swap; root's live PIE state is saved if enabled and restored after each slice. Only this qualification scheduler installs the hook. Frame: 224 bytes aligned to 16; 8 Q registers (128 B), QACC L/H (64 B), UA (16 B), packed XACC and controls (7 B), 9 padding bytes. Q patterns and control fields compared against input, all groups must differ between test contexts; remaining banks compared against canonical readback. Not an exhaustive bit-pattern test.
- S31 internal RAM bounds and 16-byte alignment checked for probe state and two stacks. No PIE access from Core0; no changes to 288-byte asynchronous trap. Two short WFI checks while registers are live count actual delivered resident timer/doorbell interrupts; IRQ_RESULT stays UNQUALIFIED unless both observe an interrupt. This only checks interrupts whose handler does not use PIE.
- Vector add4 smoke benchmark: 256 calls versus scalar volatile stores, wall-clock-derived cycles; includes function/loop overhead and interrupts, not intrinsic throughput. No audio or pixel effects changed.

## Build
Default `MYY_PIE_PROBE=ON` only when `MYY_THREAD_PROBE=ON`. Vendor assembly TU uses the S31 ESP-IDF v6.1 ISA `rv32imafc_zicsr_zifencei_zaamo_zalrsc_xesploop_xespv` (toolchain esp-15.2.0_20251204). Only pie_context.S receives this override; the component remains scalar. Host LLVM cannot assemble these mnemonics. Full S31 SDK not installed here, so target assembly/link/run unverified. If build rejects PIE instructions or hardware traps, rebuild with `-DMYY_PIE_PROBE=OFF` to use scalar path. No automatic illegal-instruction trap recovery; normal data mismatch disables only the probe and restores root. Do not turn off the service integrity gate.

## Serial
`MYYK PIE CONFIG ENABLE=1 CORE=1 FRAME_BYTES=224 ...` at boot. After AUDIO SUITE and THREAD SUITE PASS, expect `MYYK PIE CORE=1 RESULT=PASS ERR=0 QREGS=8 FRAME_BYTES=224 CHECK0=32 CHECK1=32 SWITCHES=64 GUARD=1 ... IRQ_WAIT=2 IRQ_OK=2 IRQ_RESULT=PASS DISTINCT_MASK=3f ...`. IRQ_RESULT may be UNQUALIFIED if the wait does not receive a real IRQ; not a full preemption test. ERR=1 address/core, 2 CSR not enabled, 3 pattern/distinct mismatch, 4 context mismatch, 5 IRQ preservation mismatch, 6 thread/deadline, 7 add mismatch, 8 stack/count. On failure keep full serial incl. panic if any.

## References (pinned SDK; no RTOS dependency)
- https://raw.githubusercontent.com/espressif/esp-idf/c43d665a/components/freertos/FreeRTOS-Kernel/portable/riscv/portasm.S (PIE register layout/mnemonics)
- https://raw.githubusercontent.com/espressif/esp-idf/c43d665a/components/riscv/include/riscv/csr_pie.h (CSR)
- https://raw.githubusercontent.com/espressif/esp-idf/c43d665a/components/heap/port/esp32s31/memory_layout.c (SIMD-capable internal memory)
- https://docs.espressif.com/projects/esp-idf/zh_CN/latest/esp32s31/api-reference/system/freertos_idf.html (Core1 only)

## Tests
See TEST_RESULTS_0.10.6.2.1.txt for the current build-fix tests. Previous 0.10.6.2 tests: `sh tests/run.sh` actual exit 0. Actual host cooperative scheduler with mocked PIE register bank/IRQ, 64 slice swaps, two injected corruption tests; RV32 C compile using minimal SDK address-bound stub, ordinary thread/trap assembly compiled. No target PIE machine-code verification or hardware execution. QEMU unavailable. See TEST_RESULTS_0.10.6.2.txt.

## 0.10.6.2.1 build hotfix
Fixes the unsupported xesppie architecture flag reported on ESP-IDF v6.1. No PIE instructions or runtime algorithms changed. Reconfigure or perform a clean build with MYY_PIE_PROBE enabled. Actual S31 assembly, link and hardware qualification are still pending.
