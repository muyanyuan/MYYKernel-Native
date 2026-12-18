# 0.15.12.44
Core1 ordered MD5 queue (8 x 2048 bytes), release/acquire publication, drain before final/reset/close. Core0 synchronous fallback after drain. Host regressions use synchronous MD5; target concurrency and timing not validated. Drain has no timeout if Core1 stops; experimental muted test only. SDK snapshot retained.
