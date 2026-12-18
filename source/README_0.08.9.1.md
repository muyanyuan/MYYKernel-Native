# MYYKernel Native 0.08.9.1 — square desktop and physical key probe

Based on 0.08.9. Preserves touch hit targets, gestures, dual-core mailbox, TE, DMA, and exact glass. Fixes the circular wallpaper mask for the square 460x460 desktop.

Board wiring verified against MYYPlayer V4.2 `main/core/hardware/button_service.h`, `axp2101.h`, `axp2101.c` and `main/ui/key_handler.c`: UP is AXP2101 PWRON (I2C 0x34, IRQ status 0x49); DOWN is GPIO61 active low with internal pull-up. PMU register 0x41 low four IRQ bits enabled via read-modify-write, only observed low four W1C status bits of 0x49 cleared. Shared bitbang bus is serialized on Core0. No PMU power rail, charging, hardware power-off or DAC register changes.

Short UP +1, short DOWN -1, long DOWN -10, long UP and both keys show diagnostics. Volume range 0..30, initial 15, temporary UI value only. Long UP and both-key actions intentionally do not shut down or toggle physical display yet. Holding the hardware PWRON for several seconds may still cause hardware cutoff according to original PMU configuration. Release promptly after ~1.2 seconds for the long-press test. Boot-held keys are suppressed until released where observed. Polling can miss extremely short presses or edges during bus failures. PMU startup failure leaves GPIO61 functional, and is reported in logs. No persistent volume or audio playback yet.

Build: `cd ports/s31/idf_probe`, `idf.py set-target esp32s31`, `idf.py build`. App-only flash, existing factory partition at 0x10000. Monitor `MYYK KEY HW`, `MYYK KEY EVENT`, `MYYK KEYS`.

Event IDs: 1 UP short, 2 DOWN short, 3 UP long, 4 DOWN long, 5 both. Overlay automatically hides after 1200ms. Full image link/physical board behavior not tested here; cross-compile and host tests recorded in TEST_RESULTS.txt.
