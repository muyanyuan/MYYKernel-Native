#include "player_flash_qual.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t mem[PFQ_REGION],old[PJ_BYTES];
static unsigned step,cut,erases,writes;
static bool corrupt_read,drop_erase,drop_write;
static bool rd(void *c,unsigned off,void *p,unsigned n){(void)c;assert(off>=PFQ_SCRATCH&&off<=sizeof mem&&n<=sizeof mem-off);if(++step==cut)return false;memcpy(p,mem+off,n);if(corrupt_read&&off==PFQ_SCRATCH&&n)((uint8_t *)p)[0]^=1;return true;}
static bool er(void *c,unsigned off,unsigned n){(void)c;assert(off>=PFQ_SCRATCH&&off<=sizeof mem&&n<=sizeof mem-off&&off%PJ_SECTOR==0&&n==PJ_SECTOR);erases++;if(++step==cut){memset(mem+off,0xff,n/2u);return false;}if(!drop_erase)memset(mem+off,0xff,n);return true;}
static bool wr(void *c,unsigned off,const void *p,unsigned n){(void)c;assert(off>=PFQ_SCRATCH&&off<=sizeof mem&&n<=sizeof mem-off&&!(off&3u)&&!(n&3u));writes++;bool stop=++step==cut;const uint8_t *s=p;for(unsigned i=0;i<(stop?n/2u:n);i++){assert((mem[off+i]&s[i])==s[i]);if(!drop_write)mem[off+i]&=s[i];}return !stop;}
static const pj_io io={0,sizeof mem,rd,er,wr};
static void reset(void){memcpy(mem,old,sizeof old);memset(mem+PJ_BYTES,0xff,2u*PJ_SECTOR);step=cut=erases=writes=0;corrupt_read=drop_erase=drop_write=false;}
int main(void){
    for(unsigned i=0;i<sizeof old;i++)old[i]=(uint8_t)(i*7u+41u);
    reset();assert(pfq_run(&io)==1);unsigned count=step;assert(erases==3&&writes==4&&!memcmp(old,mem,sizeof old));
    unsigned e=erases,w=writes;assert(pfq_run(&io)==2&&e==erases&&w==writes);assert(!memcmp(old,mem,sizeof old));
    for(unsigned i=1;i<=count;i++){reset();cut=i;assert(!pfq_run(&io));assert(!memcmp(old,mem,sizeof old));cut=0;step=0;unsigned r=pfq_run(&io);assert(r==1||r==2);assert(!memcmp(old,mem,sizeof old));}
    reset();drop_write=true;assert(!pfq_run(&io));assert(!memcmp(old,mem,sizeof old));
    reset();mem[PFQ_SCRATCH]=0;drop_erase=true;assert(!pfq_run(&io));
    reset();corrupt_read=true;assert(!pfq_run(&io));
    reset();assert(pfq_run(&io)==1);mem[PFQ_MARKER+8]^=1;assert(pfq_run(&io)==1);assert(!memcmp(old,mem,sizeof old));
    mem[PFQ_SCRATCH]=0;assert(!pfq_run(&io)); /* unexpected corruption, do not enable journal */
    printf("PASS qualification: %u interrupted I/O points; marker reuse without erase; false success/readback faults; journal untouched\n",count);
}
