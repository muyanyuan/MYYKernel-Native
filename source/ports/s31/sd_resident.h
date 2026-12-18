#ifndef MYY_SD_RESIDENT_H
#define MYY_SD_RESIDENT_H
#include "sd_host.h"
#include "storage_ro.h"
/* Core0 only; attach once after boot SD qualification. */
bool myy_sd_resident_attach(sd_card *,bool (*reset)(sd_card *),void (*shutdown)(void));
bool myy_sd_resident_mount_normal(sd_card *,bool (*reset)(sd_card *),void (*shutdown)(void));
bool myy_sd_resident_pending(void);
void myy_sd_resident_step(void);
void myy_sd_resident_step_mode(bool concurrent,bool (*checkpoint)(void));
void myy_sd_resident_report(void);
void myy_sd_resident_abort(void);
/* Available to future Core0 player service, after resident qualification.
 * Owner-core foreground only. Not an asynchronous file API; never call in ISR. */
st_service *myy_sd_resident_service(void);
/* Runtime prefetch: only admitted after boot qualification and high PCM water. */
enum {MYY_SD_AHEAD_IDLE,MYY_SD_AHEAD_PENDING,MYY_SD_AHEAD_ERROR};
unsigned myy_sd_resident_async_poll(void);
bool myy_sd_resident_async_can_start(void);
/* Boot triple-overlap + clean ownership + live idle async storage. */
bool myy_sd_resident_flac32_ready(void);
bool myy_sd_resident_async_drain(void);
bool myy_sd_resident_async_defer(unsigned queued,unsigned rate);
bool myy_sd_resident_async_admit(unsigned queued,unsigned rate);
/* Call only at idle root, after all source handles are closed. One attempt. */
bool myy_sd_resident_async_recover_idle(void);
void myy_sd_resident_async_prefetch(uint32_t,const fs_entry *,uint64_t);
bool myy_sd_resident_hires_prefetch(uint32_t);
void myy_sd_resident_async_report(void);
void myy_sd_resident_hires_session_begin(void);
void myy_sd_resident_hires_session_report(void);
bool myy_sd_resident_identity(uint32_t *,uint32_t *);
#endif
