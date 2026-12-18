# Independent ESP-IDF reference (not MYYKernel)
Copied from the supplied ESP-IDF v6.1 SDK `components/esp_driver_dma/test_apps/dma2d`.
Original SDK main sources and CMake unchanged. Target defaults modified for this
board: 100 MHz PSRAM instead of 250 MHz, 16 MB flash and original partition
layout. No changes to the SDK itself. Build separately, do not link this to
the native kernel. The stock tests use FreeRTOS only as a diagnostic control.
Full build and hardware have not been tested here. Verify sdkconfig speed
and partition before flashing. Flash only application image at 0x10000,
never use idf.py flash or erase-flash for this board.
Run named Unity tests `"DMA2D_M2M_1D_basic"` and `"DMA2D_M2M_2D_basic"`
one at a time in the monitor menu. If a test hangs, reset and capture its log.

0.08.2.4: test_dma2d.c adds read-only REF D2 PRE/POST register and address logs to the two basic tests. Transfer configuration and assertions unchanged. Added soc component dependency. Full build not verified here.
