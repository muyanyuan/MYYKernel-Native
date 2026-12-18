# MYYKernel Native 0.11.0.1 — SDHOST PIO and IDMAC recovery

Baseline 0.11.0: user hardware confirms controller and SDXC initialization, OCR c0ff8000, RCA 1388, 483328000 sectors (247463936000 bytes). CMD17 fails with RAW=00000824 IDSTS=0000e000 STATUS=074e8d01. RAW bit11 is FRUN (FIFO underrun/overrun), not DRTO (bit9); CD and RXDR set, DTO absent. No successful data read was observed. The precise cause (FIFO request configuration, DMA setup, bus access or other hardware issue) remains unproven. No card format or write is warranted by this log.

## Changes
- Independent PIO and IDMAC boot runs, PIO first. Each initializes the card anew with unchanged board power/clock configuration and 1-bit mode, tests LBA 0, middle, final twice. PIO reads 32-bit FIFO at offset 0x200 only while FIFO nonempty, capped at 128 words, unpacks little endian. Require CMD done + DATA_OVER, empty FIFO, exactly 128 words and both byte counters 512. All command/data errors fail closed; caller buffer is untouched until successful cleanup. PIO has no descriptor OWN or DMA enable.
- IDMAC uses single linked-list descriptor with OWN|FS|LD|CH (0x8000001c), next=0. OWN published last with fence. Stop/disable, reset FIFO+DMA and wait, enable CTRL DMA selection, reset BMOD and wait, program descriptor base AFTER SWR, enable BMOD and poll demand; verify CTRL/BMOD/DBADDR readback before CMD17. Conservative FIFO thresholds 0x10030004 (4-byte burst, RX watermark 3, TX watermark 4). Require CD, DTO, RI, OWN released, no descriptor/data/DMA errors, and both counters exactly 512. No DMA interrupt delivery or SDK SD driver.
- Record CTRL, BMOD, DBADDR, DSCADDR, BUFADDR, DES0, TCBCNT, TBBCNT, FIFO_COUNT, PIO_WORDS, FIFOTH before clearing transfer status/reset. Report both backend results independently; cross-check CRC32 of three corresponding repeated sectors and card capacity when PIO passed. Overall PASS only if both pass and CRC comparison passed. PARTIAL if one backend passes; IDMAC disabled explicitly reports SKIP, not PASS. Repeated CRC equality is not a proof of expected file content.
- Existing RF-off, audio/PIE/threads/UI/I2C tests unchanged. No write/erase/format, no runtime storage service, no filesystem mount. No changes to SD clock/pads, no UHS or 4-bit. Static DMA memory stays separate and internal SRAM direct addressing remains an assumption for IDMAC (other DMA engines previously qualified). On each run, stop/reset then gate controller; even after a failed PIO attempt the IDMAC run starts from controller/card initialization. Failure is reported rather than marking DMA qualified. MMIO bus fault/hard hang still cannot be recovered by bounded polling.

## Build / serial
Import ZIP into MYY Bin Builder. Insert backed-up card before boot. MYY_SD_PROBE=ON, MYY_SD_IDMAC_PROBE=ON defaults. -DMYY_SD_IDMAC_PROBE=OFF isolates PIO (overall PARTIAL if PIO succeeds); -DMYY_SD_PROBE=OFF removes storage boot probe. Expected (not measured):
```
MYYK 0.11.0.1 S31 SDHOST PIO and IDMAC recovery RF off
MYYK SD BACKEND=PIO RESULT=PASS ERR=0 ... READS=6 STOP=1 WRITE=0
MYYK SD DATA DIAG BACKEND=PIO ... TCBCNT=512 TBBCNT=512 FIFO_COUNT=0 PIO_WORDS=128 ...
MYYK SD BACKEND=IDMAC RESULT=PASS ERR=0 ... READS=6 STOP=1 WRITE=0
MYYK SD DATA DIAG BACKEND=IDMAC ... DES0=0000001c TCBCNT=512 TBBCNT=512 ...
MYYK SD PROBE RESULT=PASS PIO=PASS IDMAC=PASS CROSS_CRC=PASS PIO_READS=6 DMA_READS=6 WRITE=0 SCOPE=BOOT_ONLY
```
If PIO passes but IDMAC fails, physical data path is demonstrated for PIO at this clock and DMA investigation can continue independently. If both fail, examine data path and counters first; next isolate card clock/pads and FIFO semantics. No change to TF card required. If storage probing hangs, disable IDMAC first or SD probe entirely. Send all SD CONFIG/HOST/CARD/READ/BACKEND/DATA DIAG/PROBE lines and later audio results.

## Reference
- https://github.com/espressif/esp-idf/blob/c43d665a/components/soc/esp32s31/register/soc/sdmmc_reg.h (FRUN, RXDR, FIFO status)
- https://github.com/espressif/esp-idf/blob/c43d665a/components/esp_hal_sd/esp32s31/include/hal/sdmmc_ll.h (DMA enable/reset, burst encoding)
- https://docs.rs/esp32s31/latest/src/esp32s31/sdhost.rs.html (FIFO and DMA register offsets)
- https://docs.espressif.com/projects/rust/esp-hal/main/esp32s31/src/esp_hal/sdmmc/mod.rs.html (linked descriptor and reset-before-DBADDR)

## Qualification
Host mock and RV32 protocol/controller object compile passed; full `tests/run.sh` exit 0. Mock models staged FIFO arrivals, short reads, FRUN matching the user's status, CRC fault, DMA error, missing completion, response error, descriptor reset clearing DBADDR, and unchanged destination on failure. These do not establish physical DMA request behavior or data integrity on the real card. No complete S31 SDK in environment; board wrapper not compiled/linked against actual SDK, no new firmware binary generated. See TEST_RESULTS_0.11.0.1.txt.
