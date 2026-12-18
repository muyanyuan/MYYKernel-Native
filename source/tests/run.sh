#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel kernel/native.c tests/test_native.c -o "$T/test"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -pthread -I kernel kernel/native.c kernel/ipc.c tests/test_smp.c -o "$T/test_smp"
"$T/test_smp"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -pthread -I kernel kernel/resources.c tests/test_resources.c -o "$T/test_resources"
"$T/test_resources"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I graphics kernel/resources.c graphics/render.c tests/test_graphics.c -o "$T/test_graphics"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_ppa_color.c -o "$T/test_ppa_color"
"$T/test_ppa_color"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_dma2d_policy.c -o "$T/test_dma2d_policy"
"$T/test_dma2d_policy"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_amoled_protocol.c -o "$T/test_amoled_protocol"
"$T/test_amoled_protocol"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_amoled_dma.c -o "$T/test_amoled_dma"
"$T/test_amoled_dma"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_touch_model.c -o "$T/test_touch_model"
"$T/test_touch_model"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_touch_recover.c -o "$T/test_touch_recover"
"$T/test_touch_recover"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_ui_clock.c -o "$T/test_ui_clock"
"$T/test_ui_clock"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_ui_damage.c -o "$T/test_ui_damage"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_ui_te.c -o "$T/test_ui_te"
"$T/test_ui_te"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_ui_scan.c -o "$T/test_ui_scan"
"$T/test_ui_scan"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_ui_glass.c -o "$T/test_ui_glass"
"$T/test_ui_glass"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_ui_wm.c -o "$T/test_ui_wm"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_ui_wm_fast.c -o "$T/test_ui_wm_fast"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -pthread -I ports/s31 tests/test_ui_render_mail.c -o "$T/test_ui_render_mail"
"$T/test_ui_render_mail"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -pthread -I ports/s31 tests/test_desktop.c -o "$T/test_desktop"
"$T/test_desktop"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_keys.c -o "$T/test_keys"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_power.c -o "$T/test_power"
"$T/test_power"
"$T/test_keys"
"$T/test_ui_wm_fast"
"$T/test_ui_wm"
"$T/test_ui_damage"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I graphics kernel/resources.c graphics/render.c tests/test_glass_cache_rows.c -o "$T/test_glass_cache_rows"
"$T/test_glass_cache_rows"
"$T/test_graphics"
"$T/test"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_dac_model.c -o "$T/test_dac_model"
"$T/test_dac_model"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_dac_rate.c -o "$T/test_dac_rate"
"$T/test_dac_rate"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_i2s_model.c -o "$T/test_i2s_model"
"$T/test_i2s_model"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_tone_model.c -o "$T/test_tone_model"
"$T/test_tone_model"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_i2s_rates.c -o "$T/test_i2s_rates"
"$T/test_i2s_rates"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_i2s_soak.c -o "$T/test_i2s_soak"
"$T/test_i2s_soak"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_i2s_stream.c -o "$T/test_i2s_stream"
"$T/test_i2s_stream"
for long in 0 1; do
  ${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_AUDIO_LONG_SOAK=$long -I ports/s31 tests/test_audio_rt.c -o "$T/test_audio_rt"
  "$T/test_audio_rt"
done
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_pcm_engine.c -o "$T/test_pcm_engine"
"$T/test_pcm_engine"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_ahead_policy.c -o "$T/test_ahead_policy"
"$T/test_ahead_policy"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel tests/test_resident.c -o "$T/test_resident"
"$T/test_resident"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel tests/test_profile.c -o "$T/test_profile"
"$T/test_profile"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel kernel/arena.c tests/test_arena.c -o "$T/test_arena"
"$T/test_arena"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel kernel/arena.c tests/test_arena_stress.c -o "$T/test_arena_stress"
"$T/test_arena_stress"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel kernel/native.c tests/test_preempt_boot.c -o "$T/test_preempt_boot"
"$T/test_preempt_boot"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 tests/test_input_schedule.c -o "$T/test_input_schedule"
"$T/test_input_schedule"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_idle_policy.c -o "$T/test_idle_policy"
"$T/test_idle_policy"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_input_i2c_plan.c -o "$T/test_input_i2c_plan"
"$T/test_input_i2c_plan"
sh tests/test_input_i2c_mock.sh
sh tests/check_idle_integration.sh
sh tests/test_idle_runtime_mock.sh
sh tests/test_timer_rearm_mock.sh
sh tests/test_tickless_runtime_mock.sh
sh tests/check_resident_integration.sh
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -pthread -I kernel kernel/service_sync.c kernel/service_probe.c kernel/arena.c tests/test_service_sync.c -o "$T/test_service_sync"
"$T/test_service_sync"
${CC:-cc} -DNT_HOST -D_XOPEN_SOURCE=700 -std=c11 -Wall -Wextra -Werror -O2 -pthread -I kernel kernel/thread.c kernel/service_sync.c kernel/arena.c tests/test_thread.c -lm -o "$T/test_thread"
for n in 1 2 3 4 5; do "$T/test_thread"; done
${CC:-cc} -DNT_HOST -D_XOPEN_SOURCE=700 -std=c11 -Wall -Wextra -Werror -O2 -pthread -I kernel -I ports/s31 kernel/thread.c kernel/service_sync.c kernel/arena.c ports/s31/thread_runtime.c tests/test_thread_runtime.c -lm -o "$T/test_thread_runtime"
"$T/test_thread_runtime"
sh tests/check_thread_link.sh
for probe in 0 1; do
  clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=gnu11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -Wformat=2 -DMYY_THREAD_PROBE=$probe -I kernel -I ports/s31 -c ports/s31/thread_runtime.c -o "$T/thread_runtime-$probe.o"
done
clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I kernel -c kernel/thread.c -o "$T/thread.o"
clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -c ports/s31/thread_switch.S -o "$T/thread_switch.o"
echo 'PASS RV32 ilp32f thread C/runtime/assembly object compile (probe on/off, no target execution)'
clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -c ports/s31/trap_s31.S -o "$T/trap_s31.o"
echo "PASS S31 integer and F32 trap and sentinel workers RV32 assembly (object only)"
sh ports/virt/build.sh "$T/kernel.elf"
if command -v qemu-system-riscv32 >/dev/null 2>&1; then
  timeout 10 qemu-system-riscv32 -machine virt -smp 2 -m 16M -nographic -bios none -kernel "$T/kernel.elf" > "$T/serial.log" 2>&1
  cat "$T/serial.log"; grep -q 'MYYK SMP PASS' "$T/serial.log"
else
  echo 'SKIP QEMU execution: qemu-system-riscv32 not installed'
fi
# PIE runtime executes actual cooperative control flow with a mock register bank.
${CC:-cc} -DNT_HOST -D_XOPEN_SOURCE=700 -DMYY_PIE_HOST -std=c11 -Wall -Wextra -Werror -O2 -I kernel -I ports/s31 kernel/thread.c kernel/service_sync.c kernel/arena.c ports/s31/pie_runtime.c tests/test_pie_runtime.c -o "$T/test_pie_runtime"
for fault in 0 1 2; do "$T/test_pie_runtime" "$fault"; done
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 tests/test_resident_preempt.c -o "$T/test_resident_preempt"
"$T/test_resident_preempt"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 tests/test_resident_preempt_mock.c -o "$T/test_resident_preempt_mock"
"$T/test_resident_preempt_mock"
clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -c ports/s31/resident_preempt_worker.S -o "$T/resident_preempt_worker.o"
echo 'PASS RV32 resident preempt GPR/FPU non-yielding workers assembly (object only)'
sh tests/check_resident_preempt.sh

for long in 0 1; do
${CC:-cc} -DMYY_NATIVE_AUDIO_LONG=$long -DMYY_TEST_NATIVE_BACKEND -DNT_HOST -D_XOPEN_SOURCE=700 -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 kernel/thread.c kernel/service_sync.c kernel/arena.c tests/test_resident_preempt_mock.c -o "$T/test_native_preempt_mock"
"$T/test_native_preempt_mock"
done
${CC:-cc} -DNT_HOST -D_XOPEN_SOURCE=700 -std=c11 -Wall -Wextra -Werror -O2 -I kernel kernel/thread.c kernel/service_sync.c kernel/arena.c tests/test_thread_async.c -o "$T/test_thread_async"
"$T/test_thread_async"
${CC:-cc} -DNT_HOST -D_XOPEN_SOURCE=700 -std=c11 -Wall -Wextra -Werror -O2 -pthread -I kernel kernel/thread.c kernel/service_sync.c kernel/arena.c tests/test_thread_resources.c -o "$T/test_thread_resources"
"$T/test_thread_resources"
${CC:-cc} -DNT_HOST -D_XOPEN_SOURCE=700 -std=c11 -Wall -Wextra -Werror -O2 -I kernel kernel/thread.c kernel/service_sync.c kernel/arena.c kernel/wireless_abi.c tests/test_wireless_abi.c -o "$T/test_wireless_abi"
"$T/test_wireless_abi"
clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I kernel -c kernel/wireless_abi.c -o "$T/wireless_abi.o"
echo 'PASS RV32 wireless bridge object compile (not vendor archive link)'
python3 tests/test_wireless_audit.py

python3 tests/test_wifi_contract.py
${CC:-cc} -DNT_HOST -D_XOPEN_SOURCE=700 -std=c11 -Wall -Wextra -Werror -O2 -I kernel kernel/thread.c kernel/service_sync.c kernel/arena.c kernel/wireless_abi.c tests/test_wireless_extended.c -o "$T/test_wireless_extended"
"$T/test_wireless_extended"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 kernel/sd_native.c ports/s31/sd_host.c tests/test_sd_native.c -o "$T/test_sd_native"
"$T/test_sd_native"
for f in kernel/sd_native.c ports/s31/sd_host.c; do
  clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I kernel -I ports/s31 -c "$f" -o "$T/$(basename "$f").o"
done
echo 'PASS RV32 SD protocol and host objects (no hardware or SDK link)'
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel kernel/fs_ro.c kernel/sd_native.c tests/test_fs_ro.c -o "$T/test_fs_ro"
"$T/test_fs_ro"
clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I kernel -c kernel/fs_ro.c -o "$T/fs_ro.o"
echo 'PASS RV32 read-only filesystem object compile (not target execution)'

${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_FS_HOST_TEST -I kernel -I ports/s31 kernel/sd_native.c kernel/fs_ro.c ports/s31/fs_probe.c tests/test_fs_fast_probe.c -o "$T/test_fs_fast_probe"
"$T/test_fs_fast_probe"

${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_STORAGE_HOST_TEST -I kernel -I ports/s31 kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/sd_resident.c tests/test_storage_resident.c -o "$T/test_storage_resident"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_STORAGE_HOST_TEST -DMYY_SD_ASYNC_PROBE=1 -I kernel -I ports/s31 kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/sd_resident.c tests/test_storage_resident.c -o "$T/test_storage_resident_async"
sh tests/check_playback_ahead.sh
"$T/test_storage_resident_async"
"$T/test_storage_resident"
clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I kernel -c kernel/storage_ro.c -o "$T/storage_ro.o"
# Vendor headers are unavailable: compile the actual RV32 source with minimal
# watchdog declarations and a PSRAM section attribute stub, not fake hardware tests.
mkdir -p "$T/storage_stub/soc"
printf '#define REG_WRITE(a,b) ((void)(a),(void)(b))\n' > "$T/storage_stub/soc/soc.h"
printf '#define RTC_WDT_WPROTECT_REG 0u\n#define RTC_WDT_FEED_REG 4u\n#define RTC_WDT_FEED 1u\n' > "$T/storage_stub/soc/rtc_wdt_reg.h"
printf '#define EXT_RAM_BSS_ATTR __attribute__((section(".ext_ram.bss.myy")))\n' > "$T/storage_stub/esp_attr.h"
for div1 in 0 1; do
  clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I kernel -I ports/s31 -I "$T/storage_stub" -DMYY_SD_CLOCK_DIV1=$div1 -c ports/s31/sd_resident.c -o "$T/sd_resident-$div1.o"
done
echo 'PASS RV32 resident storage objects (both divider settings, stub watchdog/section declarations; no full S31 link)'

sh tests/check_storage_abi.sh
sh tests/check_cache_read.sh
sh tests/check_audio_cache_perf.sh
sh tests/check_input_window.sh

${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel tests/test_storage_overlap.c -o "$T/test_storage_overlap"
"$T/test_storage_overlap"

sh tests/check_storage_wait_adapter.sh

${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_wav.c -o "$T/test_wav"
"$T/test_wav"
sh tests/check_wav_integration.sh
sh tests/check_wav_pcm_pipeline.sh
sh tests/check_live_volume.sh
if command -v flac >/dev/null 2>&1; then
    python3 tests/test_flac_vectors.py
else
    echo 'SKIP independent FLAC vectors (Xiph flac executable required)'
fi

sh tests/check_mp3_fpu_gate.sh

${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_source_control.c -o "$T/test_source_control"
"$T/test_source_control"

${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_music_library.c -o "$T/test_music_library"
"$T/test_music_library"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel kernel/mp3_stream.c tests/test_mp3_preflight.c -o "$T/test_mp3_preflight"
"$T/test_mp3_preflight"
sh tests/check_real_mp3.sh
if command -v ffmpeg >/dev/null 2>&1; then
    sh tests/check_fast_mp3.sh
    if command -v flac >/dev/null 2>&1 && command -v metaflac >/dev/null 2>&1; then
        sh tests/check_fast_flac.sh
    fi
fi

sh tests/check_media_controller.sh
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel tests/test_play_order.c -o "$T/test_play_order"
"$T/test_play_order"

${CC:-cc} -DMYY_NORMAL_PLAYER=1 -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 tests/test_library_ui.c -o "$T/test_library_ui"
"$T/test_library_ui"

sh tests/check_library_abi.sh
sh tests/check_library_cache.sh
sh tests/check_player_persistence.sh
sh tests/check_persist_controller.sh
sh tests/check_player_flash_abi.sh
sh tests/check_player_partition.sh
sh tests/check_player_flash_qual.sh
python3 tests/check_persistence_build_audit.py
python3 tests/check_persistence_cmake.py

sh tests/check_source_restart.sh
python3 tests/check_analog_defaults.py
