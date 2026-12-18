#!/bin/sh
# Compile the actual service-layer suffix with real portable model headers.
# Hardware operations are declarations only; this does not validate register code.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include "ui_render_mail.h"
#include "ui_clock.h"
#include "tone_model.h"
#include "power_model.h"
#include "resident.h"
#include "profile.h"
#include "input_schedule.h"
#include "idle_runtime.h"
#include "thread_runtime.h"
#include "player_flash.h"
#include "release_identity.h"
#if MYY_PERSIST_FLASH
static bool dma_active;
#endif
/* Size-only placeholders for hardware-owned arrays outside suffix. */
static unsigned char frames[1],ui_patch[1],rect_wire[1],glass_bg[1],glass_cache[1],glass_low[1],glass_scratch[1],descs[1],glass_tile[1];
#ifndef MYY_DESKTOP_MODE
#define MYY_DESKTOP_MODE 1
#endif
static myy_desktop desktop;
static myy_desktop_scene desktop_scene,power_scene;
static myy_wm wm;
static myy_wm_scene scene;
static myy_wm_fast_scene fast_scene;
static unsigned wm_raises,wm_hides,wm_shows,wm_dual,glass_frames;
static uint32_t render_job_max;
static myy_render_mail render_mail;
static _Atomic unsigned render_start_flag,render_online,panel_job;
static myy_render_stats power_stats;
static bool te_enabled;
extern myy_render_stats render_stats(void);
extern bool ui_glass_init(void),ui_fast_verify(void),ui_full(bool);
extern bool ui_batch_send(myy_ui_batch,uint32_t),ui_damage(myy_wm_view,myy_wm_view,uint32_t);
extern bool panel_sleep(void),panel_wake(void),te_qualify(void);
extern void te_gpio_init(void),myy_rwdt_feed(void),esp_rom_delay_us(uint32_t);
extern uint32_t cycles(void);
extern int esp_rom_printf(const char *,...) __attribute__((format(printf,1,2)));
extern bool myy_touch_init(void),myy_touch_retry(void),myy_touch_read(myy_touch *);
extern bool myy_keys_hw_init(void),myy_keys_hw_down(void),myy_keys_hw_irq(unsigned *);
extern unsigned myy_power_hw_status(void);
extern bool myy_power_hw_off(void);
C
sed -n '/^\/\* Core1 owns render and panel operations/,$p' ports/s31/amoled_probe.c >> "$T/check.c"
for mode in 0 1; do
  for storage in 0 1; do
    for overlap in 0 1; do
    ${CC:-cc} -std=c11 -Wall -Wextra -Werror -Wformat=2 -fsyntax-only -DMYY_DESKTOP_MODE=$mode -DMYY_SD_AUDIO_OVERLAP=$overlap -DMYY_SD_RESIDENT=$storage -DMYY_NATIVE_PREEMPT_PROBE=$storage -I kernel -I ports/s31 "$T/check.c"
    done
    if [ "$storage" = 1 ]; then
      ${CC:-cc} -std=c11 -Wall -Wextra -Werror -Wformat=2 -fsyntax-only -DMYY_DESKTOP_MODE=$mode -DMYY_SD_AUDIO_OVERLAP=1 -DMYY_SD_RESIDENT=1 -DMYY_NATIVE_PREEMPT_PROBE=1 -DMYY_WAV_PLAYER=1 -I kernel -I ports/s31 "$T/check.c"
      ${CC:-cc} -std=c11 -Wall -Wextra -Werror -Wformat=2 -fsyntax-only -DMYY_NORMAL_PLAYER=1 -DMYY_DESKTOP_MODE=$mode -DMYY_SD_AUDIO_OVERLAP=1 -DMYY_SD_RESIDENT=1 -DMYY_NATIVE_PREEMPT_PROBE=1 -DMYY_WAV_PLAYER=1 -I kernel -I ports/s31 "$T/check.c"
    fi
  done
done
${CC:-cc} -std=c11 -Wall -Wextra -Werror -Wformat=2 -fsyntax-only -DMYY_PERSIST_FLASH=1 -DMYY_NORMAL_PLAYER=1 -DMYY_DESKTOP_MODE=1 -DMYY_SD_AUDIO_OVERLAP=1 -DMYY_SD_RESIDENT=1 -DMYY_NATIVE_PREEMPT_PROBE=1 -DMYY_WAV_PLAYER=1 -I kernel -I ports/s31 "$T/check.c"
echo 'PASS resident S31 service-layer syntax/type/format check (hardware declarations only, both desktop modes)'
