#ifndef MYY_FS_RO_H
#define MYY_FS_RO_H
#include <stdint.h>
#include <stdbool.h>
/* Exclusive foreground reader. No media writes, allocation, or global state. */
typedef enum { FS_OK=0, FS_END=1, FS_IO=2, FS_FORMAT=3, FS_RANGE=4, FS_CHAIN=5, FS_UNSUPPORTED=6 } fs_result;
typedef struct {void *ctx; uint64_t sectors; bool (*read)(void *,uint64_t,uint8_t[512]);} fs_device;
typedef struct {fs_device dev; uint64_t base,total,fat,heap; uint32_t clusters,spc,root,serial; unsigned kind,partition; uint64_t cached; bool cache_ok; uint8_t cache[512];} fs_volume;
typedef struct {uint32_t first; uint64_t size,valid; bool contiguous,dir; char name[766];} fs_entry;
typedef struct {fs_volume *v; uint32_t first,cluster,anchor,power,span; uint64_t size,valid,pos,index; bool contiguous,unbounded;} fs_file;
typedef struct {fs_file stream; uint16_t name[260]; unsigned ordinal,checksum;} fs_dir;
typedef struct {uint32_t first,count,index;} fs_run;
/* Idle-only FAT chain preflight; output not usable unless FS_OK. */
fs_result fs_map_runs(const fs_file *,fs_run *,unsigned,unsigned,unsigned *);
fs_result fs_mount(fs_volume *,fs_device);
fs_result fs_root(fs_volume *,fs_dir *);
fs_result fs_dir_open(fs_volume *,const fs_entry *,fs_dir *);
fs_result fs_next(fs_dir *,fs_entry *);
fs_result fs_open(fs_volume *,const fs_entry *,fs_file *);
fs_result fs_seek(fs_file *,uint64_t);
fs_result fs_read(fs_file *,uint8_t *,unsigned,unsigned *);
#endif
