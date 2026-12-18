# S31 0.07 dual-core probe
SDK reference: esp_system/port/cpu_start.c (core1 early init + resume gate),
esp_system/startup.c (weak start hooks and startup table),
soc/esp32s31/include/soc/interrupt_reg.h (per-core CLIC alias),
soc/esp32s31/register/soc/{systimer_reg.h,interrupt_core0_reg.h,interrupt_core1_reg.h}.
The verified 0.06.2 integer trap context is preserved, except IRQ stack selection
now uses mhartid. No FPU or proprietary SIMD state is saved. Both hooks intentionally
bypass IDF core/secondary component init. Do not use normal ESP-IDF drivers from
native tasks until required dependencies have been ported. No IPI or PSRAM/DMA
hardware test in this release. See root README for safe flash procedure.


0.07.1: see root README for PSRAM/doorbell test. Existing earlier port notes are historical; this version does not yet validate GDMA.

## 0.08.2
New early boot exclusive PPA blend/SRM tests in ppa_probe.c; see root README. No new board display driver. DMA TX writeback and SRM geometry must be verified on real hardware.

## 0.09.5 audio IRQ
Core0 CLIC 20 is reserved for AHB PDMA OUT CH0 while the digital suite runs. Existing trap dispatch returns the interrupted integer frame unchanged; no scheduler context switch. IRQ handler is integer-only. Future FPU/SIMD task switching remains out of scope. No S31 cross-compilation or hardware test was possible in the release environment.
