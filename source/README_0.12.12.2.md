# MYYKernel Native 0.12.12.2 — GCC strict indentation fix

Base: 0.12.12.1. User reports GCC 15.2.0 -Werror=misleading-indentation at player_flash.c lines 113, 114, 124. Reproduced all three diagnostics with GCC 14.2 host syntax check against declaration stubs before modification.

Changes: explicit braces and separate statements in raw_read/raw_erase/raw_write, explicit nested loops for park/unpark timeout. No intended change to operation order, predicates, bounds, IRQ restoration, dual-hart handshake, partition addresses, or Flash qualification policy. Version banner updated. Existing dependency fix retained. No warning disabled. Regression tests/check_player_flash_abi.sh now includes GCC strict syntax-only checks for both persistence ON and OFF as well as the existing Clang RV32 object checks; GCC executable can be selected via GCC environment variable. tests/run.sh already calls this script.

Build flags unchanged:
```
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_SOURCE_ANALOG=ON
-DMYY_SOURCE_ANALOG_HIGH=OFF
-DMYY_PERSIST_FLASH=ON
```

Expected boot banner: `MYYK 0.12.12.2 S31 automatic persistence qualification RF off`.

Use a clean build. First migration must follow README_0.12.12.md: backup, partition audit, correct bootloader/table/app; do not erase full Flash. Partition layout unchanged from 0.12.12. If already migrated and audited, follow normal app update procedure.

See TEST_RESULTS_0.12.12.2.txt. Targeted software regression passed. Host GCC 14.2 is not target GCC 15.2.0; SDK declarations are stubs. No complete S31 SDK compile/link, full suite, or physical Flash verification performed in this revision.
