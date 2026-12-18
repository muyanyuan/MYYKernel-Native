# 0.15.12.31
- Record boot/mount FLAC32 muted-only admission including triple cleanup and live idle async state.
- Triple qualification result now includes cleanup, not merely overlap timing.
- Count completed high-rate input prefill windows only; reject before DMA if submit/drain leaves async storage unavailable, faulted, or wide qualification lost. No-plan at EOF/cache-full remains valid.
- Normal analog settings, flash layout, SDK and toolchain unchanged. Actual on-device playback still needs validation.
