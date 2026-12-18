# MYYKernel Native 0.15.0 • ESP32-S31

Built with the existing v6.1-dirty SDK and GCC 15.2.0, using the 0.14.8 sdkconfig and the TRIM ON options in README_0.14.7.md. Select the analog options below explicitly. Use separate build directories for comparison. App offset 0x10000. Partition SHA256 02b6d2b3257001da7886a312e91190a82892817847a5c7e1fb95e1b6e661070d.

| Variant | MYY_SOURCE_ANALOG | MYY_SOURCE_ANALOG_HIGH | Intended use |
|---|---|---|---|
| PLAYER | ON | OFF | 32, 44.1, 48 kHz analog |
| ANALOG192 | ON | ON | Experimental additional 88.2, 96, 176.4, 192 kHz analog |
| DIGITAL384 | OFF | OFF | Digital test, headphone output off. PCM WAV up to 384 kHz |

WAV supports mono/stereo integer 16/24 bit including 352.8 and 384 kHz. FLAC limits unchanged. Only qualified rates are admitted. Reduced full-queue idle cap at high rates. Asynchronous current-file prefetch through 96 kHz subject to reserve and observed SD latency. Above 96 kHz synchronous reads remain a timing risk. Cross-track offers limited to <=48 kHz.

Long tagged MP3 successors can follow FAT links from resident sectors. The planner requests missing FAT or payload lines through the existing async path. One extra FAT sector per service, reset at unmount. Each speculative slice can advance at most eight clusters. Large initial ID3 skips, missing cache data, invalid chains or insufficient time may prevent continuous handoff. Read-only media assumed unchanged while mounted.

Run sh tests/check_hires150.sh under Linux with GCC, UBSan and Python 3. See regression150.log. The synthetic silent MP3 uses 201 physical frames and 512-byte clusters spaced three sectors apart. Preparation offers fell from 301 to 21 with the dedicated FAT cache, versus 10 for contiguous data. These are simulated offers, not SD timings. No real music listening test, on-device boot or analog measurement of 0.15.0 yet.

Device checks: start with PLAYER and check version, READY, library, and MP3 LONG_SCAN, TRIM ACTIVE, underruns and CRC at natural EOF. Use DIGITAL384 for 96/192/352.8/384 kHz WAV before analog tests. Check HIRES, DMA_HZ, MIN_AHEAD, MAX_POLL_GAP_US, UNDERRUN, CRC_ERR and IRQ_FAULT. Qualify ANALOG192 with a dummy load and physical output measurements at each rate, starting at 88.2/96 kHz.

## App SHA256

- MYY_0.15.0_ANALOG192_0x10000.bin 9f9e9d96b65e4ce71331aecc421a3525cd0a996d8f52735cb03d0f86400ec27d
- MYY_0.15.0_DIGITAL384_0x10000.bin 36be92281f9157784ad97410e83abfcd893f39140fa86f094b40cb0020a29345
- MYY_0.15.0_PLAYER_0x10000.bin 04b64287797844048b14f7ca313d1631cdd4105e6ed437a96c6bd82d699f6710
