#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "player_journal.h"
#include "flac_md5.h"
#define DATA_BASE 0x310000u
#define DATA_SIZE 0x100000u
#define TABLE_BYTES 0xc00u
C
sed -n '/^static bool table_check(/,/^}/p' ports/s31/player_flash.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
static uint8_t table[TABLE_BYTES];
static void entry(unsigned index,const char *name,unsigned type,unsigned sub,unsigned addr,unsigned size){uint8_t *p=table+32u*index;memset(p,0,32);p[0]=0xaa;p[1]=0x50;p[2]=type;p[3]=sub;pj_put(p+4,addr);pj_put(p+8,size);memcpy(p+12,name,strlen(name));}
static void sign(unsigned count){uint8_t *p=table+count*32u;memset(p,0xff,32);p[0]=p[1]=0xeb;flac_md5 md;flac_md5_init(&md);flac_md5_update(&md,table,count*32u);flac_md5_final(&md,p+16);}
int main(void){
    memset(table,0xff,sizeof table);entry(0,"nvs",1,2,0x9000,0x6000);entry(1,"phy_init",1,1,0xf000,0x1000);entry(2,"factory",0,0,0x10000,0x300000);entry(3,"myy_store",1,0x40,DATA_BASE,DATA_SIZE);entry(4,"cdrom",1,66,0x410000,0x1f0000);entry(5,"font",1,65,0x600000,0x600000);entry(6,"ota_0",0,0x10,0xc00000,0x400000);sign(7);assert(table_check(table));
    pj_put(table+2*32+8,0x400000);sign(7);assert(!table_check(table));pj_put(table+2*32+8,0x300000);sign(7);
    table[3*32+28]=1;sign(7);assert(!table_check(table));table[3*32+28]=0;sign(7);
    table[3*32+12]='x';sign(7);assert(!table_check(table));table[3*32+12]='m';sign(7);assert(table_check(table));
    memcpy(table+7*32,table+3*32,32);sign(8);assert(!table_check(table));memset(table+7*32,0xff,64);sign(7);
    pj_put(table+4*32+4,DATA_BASE);sign(7);assert(!table_check(table));pj_put(table+4*32+4,0x410000);sign(7);assert(table_check(table));
    table[7*32+16]^=1;assert(!table_check(table));sign(7);assert(table_check(table));table[8*32]=0;assert(!table_check(table));table[8*32]=0xff;assert(table_check(table));
    memset(table+3*32,0xff,32);assert(!table_check(table));
    puts("PASS exact partition layout guard, MD5, old/overlap/flag/name/duplicate/missing/tail rejection (host parser only)");
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -I kernel "$T/check.c" kernel/flac_md5.c -o "$T/check"
"$T/check"
