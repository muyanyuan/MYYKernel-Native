# MYYKernel Native 0.12.12.1 — persistence build dependency fix

Fixes the reported `player_flash.c: fatal error: esp_flash.h: No such file or directory` on ESP-IDF S31 c43d665a. The user observed missing spi_flash, efuse and esp_hw_support in main.priv_reqs in project_description.json.

- Declare `spi_flash efuse esp_hw_support` unconditionally in `idf_component_register(PRIV_REQUIRES ...)`. IDF discovers dependencies before configuration options are available. No manual include paths and no disabling persistence as a workaround.
- Declare MYY_PERSIST_FLASH once, immediately after MYY_NORMAL_PLAYER in the component's CMakeLists. Remove the premature duplicate at project level. Fresh normal builds default ON, diagnostic builds OFF. Existing cached or explicit choices remain respected; use explicit ON for the upgrade.
- The player_flash.c source and MYY_PERSIST_FLASH=1 definition remain conditional, along with all existing safety guards. The component dependency graph is stable even for OFF; this may change linked SDK component selection, so the real SDK link/size audit is still required.
- Only the build registration, boot version string, docs and regression tests are changed. Flash adapter, partition layout, journal, audio and SD behavior unchanged.

## Build
Import the complete ZIP and regenerate the build directory (idf.py fullclean, or clean rebuild in MYY Bin Builder). Use the existing SDK and these CMake flags:
```
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_SOURCE_ANALOG=ON
-DMYY_SOURCE_ANALOG_HIGH=OFF
-DMYY_PERSIST_FLASH=ON
```
Check main priv_reqs in generated project_description.json includes spi_flash, efuse and esp_hw_support. Check the player_flash.c entry in compile_commands.json includes the SDK spi_flash/include path. Then complete the full build and run the pre-existing read-only audit:
```
python tools/audit_persistence_build.py ports/s31/idf_probe/build
```
Follow README_0.12.12.md for the first partition migration, backup and physical qualification. This hotfix does not change the 0.12.12 layout. If the migration has not yet occurred, do not flash only the app or erase the full chip. Expected banner: `MYYK 0.12.12.1 S31 automatic persistence qualification RF off`.

## Tests and limitations
See TEST_RESULTS_0.12.12.1.txt for current tests. The early registration test uses actual CMake component source with a mock of IDF's early expansion; the host configure test checks normal/diagnostic defaults, explicit overrides, cached choices and source/definition gating. Neither is an actual SDK build. The complete c43d665a SDK/toolchain and device are not installed here. Full link, real header API compatibility and physical Flash operation remain unverified. No prior full-suite results are claimed for this hotfix.

Reference: https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/build-system.html (component requirements must not depend on configuration options).
