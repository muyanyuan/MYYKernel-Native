/* Exercise exact production reader vs independent bit-level oracle. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/flac_pcm.c"
static uint32_t rng=0x15126001u;
static unsigned next(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static unsigned crc16_ref(unsigned c,unsigned b){c^=b<<8;for(unsigned j=0;j<8;j++)c=((c<<1)^((c&32768u)?0x8005u:0u))&65535u;return c;}
int main(void){
    unsigned count=0,errors=0;flac_decoder d={0};
    for(unsigned j=0;j<256;j++)d.table[j]=(uint16_t)crc16_ref(0,j);
    for(unsigned c=0;c<65536;c++){
        unsigned a=next()&255u,b=next()&255u;
        assert(crc16_pair(&d,c,a,b)==crc16_ref(crc16_ref(c,a),b));
    }
    puts("PASS 65536 CRC16 two-byte states vs independent polynomial");
    for(unsigned h=0;h<2;h++)for(unsigned bits=0;bits<8;bits++)for(unsigned n=0;n<=32;n++)for(unsigned trial=0;trial<64;trial++){
        uint8_t bytes[6];for(unsigned j=0;j<6;j++)bytes[j]=(uint8_t)next();
        d.bad=d.io=false;d.header=h;d.crc16=next()&65535u;d.crc8=next()&255u;d.bits=bits;d.byte=bytes[0];d.used=0;d.avail=5;d.pos=5;d.size=5;d.frame_limit=5;d.frame_bytes=0;
        memcpy(d.input,bytes+1,5);unsigned c=d.crc16,c8=d.crc8;
        uint32_t v=0;unsigned pos=8-bits;
        for(unsigned k=0;k<n;k++,pos++)v=(v<<1)|((bytes[pos/8]>>(7-pos%8))&1u);
        unsigned used=n>bits?(n-bits+7u)/8u:0;
        for(unsigned j=1;j<=used;j++){c=crc16_ref(c,bytes[j]);if(h)c8=crc8_byte(c8,bytes[j]);}
        assert(get(&d,n)==v);assert(!d.bad&&d.used==used&&d.frame_bytes==used&&d.crc16==c&&d.crc8==c8);
        assert(d.bits==bits+used*8-n);if(d.bits)assert(d.byte==bytes[used]);count++;
        if(used>=2){d.bad=d.io=false;d.bits=bits;d.byte=bytes[0];d.used=0;d.avail=5;d.frame_limit=used-1;d.frame_bytes=0;(void)get(&d,n);assert(d.bad&&d.used==used-1);errors++;}
    }
    printf("PASS %u exact bitreader/CRC states, %u truncated-frame limit cases\n",count,errors);
    unsigned rice_count=0;
    for(unsigned bits=0;bits<8;bits++)for(unsigned k=0;k<=30;k++)for(unsigned trial=0;trial<256;trial++){
        uint8_t bytes[8];for(unsigned j=0;j<8;j++)bytes[j]=(uint8_t)next();
        d.bad=d.io=false;d.header=false;d.crc16=next()&65535u;d.bits=bits;d.byte=bytes[0];d.used=0;d.avail=7;d.pos=7;d.size=7;d.frame_limit=7;d.frame_bytes=0;
        memcpy(d.input,bytes+1,7);
        flac_decoder old=d;
        unsigned q=unary(&old);uint32_t r=get(&old,k),u=(q<<k)|r;
        int32_t expected=(int32_t)(u>>1)^-(int32_t)(u&1u),actual=0;
        bool ok=!old.bad&&q<=(UINT32_MAX>>k);
        assert(rice_value(&d,k,&actual)==ok);
        if(ok){assert(actual==expected);assert(d.used==old.used&&d.bits==old.bits&&d.frame_bytes==old.frame_bytes&&d.crc16==old.crc16);if(d.bits)assert(d.byte==old.byte);}
        rice_count++;
    }
    printf("PASS %u Rice codes including empty live byte, long unary and overflow\n",rice_count);
    return 0;
}
