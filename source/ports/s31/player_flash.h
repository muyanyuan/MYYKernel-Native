#ifndef MYY_PLAYER_FLASH_H
#define MYY_PLAYER_FLASH_H
#include "player_journal.h"
#ifndef MYY_PERSIST_FLASH
#define MYY_PERSIST_FLASH 0
#endif
/* Native port: exact partition check and runtime qualification before journal access. */
#if MYY_PERSIST_FLASH
void myy_player_flash_init_early(void);
void myy_player_flash_render_online(void);
void myy_player_flash_render_checkpoint(void);
const pj_io *myy_player_flash_io(void);
#endif
#endif
