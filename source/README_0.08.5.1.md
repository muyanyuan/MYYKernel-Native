# MYYKernel Native 0.08.5.1 — persistent touch probe

Based on 0.08.5. The original app boot watchdog is inherited from the existing bootloader; previous firmware had no RWDT feeding and terminated the UI probe after four seconds. This revision preserves the configured watchdog stages, timeout, flashboot enable and SWD configuration. No bootloader changes.

- Core 0 feeds RWDT using the S31 SDK register sequence (unlock 0x50D83AA1, write FEED bit, lock) at entry and after completed boot checkpoints.
- After the existing dual-core regression succeeds, the CST820/UI probe remains in a persistent loop. Feed approximately every 250 ms after a bounded loop iteration, never from a timer ISR or inside hardware wait loops. Bounded touch read failures are reported, not intentionally reset (the controller might be idle). A fatal display failure returns to the non-feeding halt path.
- Logs RWDT CONFIG0, stage-0 HOLD and SWD at startup. UI READY and UI ALIVE every nominal 5 seconds, touch event logs retained. Clock handles 32-bit mcycle wrap using incremental unsigned differences, assumes 300 MHz as in the previous probe.
- Retains existing panel, QSPI40 DMA, touch pins, dual-core, DMA2D, GDMA, PSRAM, IPC and IPI regression. Core 1 halts after regression as before. Persistent UI is not yet an IRQ-driven runtime or a production system watchdog supervisor.
- Complete IDF firmware and actual hardware stability are unverified; watchdog reset source is not established by earlier USB disconnect alone.

## Build
In ports/s31/idf_probe:
```
idf.py set-target esp32s31
idf.py build
```
After confirming the previous full flash/factory backups, security settings, and app size, flash only factory:
```
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
idf.py -p COM3 monitor
```
Expected `MYYK UI READY: drag the blue card; persistent probe` then repeated `MYYK UI ALIVE ms=... samples=... errors=... events=... moves=... bad=...`. Observe for at least 30 s; drag repeatedly. If resets continue, capture the startup RWDT line and the last lines before reset, including ROM reset reason if available. If UI stays alive but touch cannot move, provide touch ID, ACK and ALIVE values. Restore factory backup if necessary. Do not erase flash or replace bootloader.

See README_0.08.5.md for original touch and board details.
