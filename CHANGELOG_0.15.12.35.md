# 0.15.12.35
- Device 0.15.12.34 log confirms full MP3 index reused twice on track 386, 0 demand index reads on reopen; triple qualification 529717 FPS, 523 us max poll, 2048 successful reads. Boot diagnostic section appears twice; no raw reset reason or panic captured. Do not infer cause.
- Save verified MP3 prefixes accumulated by normal sequential decode or resident cache scan, not only demand seeks. At least 32 MPEG headers; initial 16-header preflight alone never saves. Protect longer partial entry from shorter listening-only auditions; keep a separate full slot. No added PSRAM slots or Flash writes. Mount/file identity unchanged; refactor shared identity comparison. Log save kind and counts.
- Print CPU0/CPU1 raw ROM reset causes at native startup before RTOS constructors. No reset policy or DAC safety change.
- Regression includes four real MP3 inputs and exact suffix PCM comparison, cross-format and gapless, high-rate guards. Full hardware regression pending.
