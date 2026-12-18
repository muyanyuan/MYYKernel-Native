#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/flac_pcm.c"
static unsigned crc_ref(unsigned c,unsigned v){c^=v<<8;for(unsigned i=0;i<8;i++)c=((c<<1)^((c&32768u)?0x8005u:0u))&65535u;return c;}
static unsigned rnd=0x15121101u;
static unsigned rand32(void){rnd^=rnd<<13;rnd^=rnd>>17;rnd^=rnd<<5;return rnd;}
static void bit(uint8_t *p,unsigned *pos,unsigned v){if(v)p[*pos/8]|=1u<<(7u-*pos%8u);++*pos;}
int main(void){
    flac_decoder d={0};unsigned cases=0,failures=0;
    for(unsigned i=0;i<256;i++)d.table[i]=(uint16_t)crc_ref(0,i);
    for(unsigned k=0;k<=30;k++)for(unsigned bits=0;bits<8;bits++)for(unsigned q=0;q<=64;q++){
        uint8_t bytes[16]={0};unsigned pos=8u-bits;
        for(unsigned i=0;i<q;i++)bit(bytes,&pos,0);
        bit(bytes,&pos,1);unsigned r=rand32()&((1u<<k)-1u);
        for(unsigned i=k;i;i--)bit(bytes,&pos,(r>>(i-1u))&1u);
        unsigned used=(pos+7u)/8u-1u;
        d.bad=d.io=d.header=false;d.bits=bits;d.byte=bytes[0];d.used=0;d.avail=15;d.pos=d.size=15;d.frame_bytes=0;d.frame_limit=15;d.crc16=0;
        memcpy(d.input,bytes+1,15);int32_t result=0;bool ok=rice_value(&d,k,&result);
        uint64_t u=((uint64_t)q<<k)|r;
        assert(ok==(u<=UINT32_MAX));
        if(ok){int64_t expected=(u&1)?-(int64_t)((u>>1)+1):(int64_t)(u>>1);assert(result==expected);}
        assert(!d.bad&&d.used==used&&d.bits==used*8u+bits-q-1u-k);unsigned crc=0;for(unsigned i=1;i<=used;i++)crc=crc_ref(crc,bytes[i]);assert(d.crc16==crc);cases++;
        if(used>=2){d.bad=d.io=false;d.bits=bits;d.byte=bytes[0];d.used=d.frame_bytes=0;d.frame_limit=used-1;assert(!rice_value(&d,k,&result)&&d.bad);failures++;}
    }
    printf("PASS %u Rice code and CRC states, %u truncated inputs\n",cases,failures);return 0;
}
