# MYYKernel Native 0.08.9.2 — S31 native power probe

Base: 0.08.9.1, square desktop and physical keys. No RTOS in the native probe.

Original V4.2 reference: `main/ui/key_handler.c`, `main/core/hardware/display.c`, `main/core/hardware/axp2101.c`, `main/core/utils/fake_shutdown.c`, `main/core/hardware/button_service.c` from MYYPlayer_V42_PO_LO_Pause_Fix_Full.zip.

- Boot: existing board PMU PWRON/USB power-on hardware and original bootloader. No PMU power-on configuration modified. Actual power-on duration depends on existing PMU configuration.
- Both keys (press together, release both): toggle real panel sleep/wake. Core1 drains previous display work then owns DCS 0x28 + 0x10. No touch reads or normal render submissions while asleep. Wake: DCS 0x11 + 120 ms, full existing init command sequence (brightness zero), full-frame redraw, brightness 0x40, TE requalification. Core0 alone feeds watchdog. CPU is not in deep sleep; no CPU frequency changes.
- Upper long: 1200 ms screen on, 900 ms screen off. Shutdown accepted only with readable PMU status, battery present, VBUS not good and not charging by current direction. Panel sleeps first. Core0 repeats power-source checks and uses read-modify-write of 0x10 bit0 only. If still powered after 300 ms, report and allow both-key wake. No repeated power-off writes.
- USB charging: shutdown blocked rather than entering original charge-only mode (not implemented). No charge or rail parameters changed. No auto shutdown/auto screen timeout yet.
- Upper/lower short when on: volume test +/-1; lower long -10. When asleep: reserved media actions logged only, no playback yet. Boot key guard 1200 ms, held boot event suppression, new touch ignored until release after wake. New input during transition ignored. Native audio, filesystem, storage flush and charger UI are not implemented; this shutdown probe must be extended with those services before production.
- Test on battery for true shutdown; USB serial will disconnect on power-off. Do not hold PWRON for 4 seconds (hardware force-off). Release boot key promptly. Confirm normal physical keys before testing shutdown. If no response, reconnect USB for recovery using original bootloader. Preserve backup of original firmware. No hardware measurements or full image link were performed in this environment.

Build with the existing ESP-IDF S31 environment:
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
idf.py -p COM3 monitor
```
