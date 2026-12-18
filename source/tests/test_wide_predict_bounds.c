/* Direct exercise of actual decoder internals, host UBSan. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/flac_pcm.c"
static uint32_t rng=0x15124001u;
static uint32_t next(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
int main(void){
    int32_t pcm[32],coef[32];int64_t side[32];unsigned count=0,nar=0;
    for(unsigned w=1;w<=33;w++)for(unsigned n=1;n<=32;n++)for(unsigned trial=0;trial<32;trial++){
        int64_t mag=(int64_t)1<<(w-1); int64_t oracle=0;
        for(unsigned j=0;j<n;j++){
            int64_t x=trial==0?-mag:trial==1?mag-1:(int64_t)(((uint64_t)next()<<1|1u)&(uint64_t)(2*mag-1))-mag;
            side[n-1-j]=x;pcm[n-1-j]=(int32_t)x;
            coef[j]=trial<2? (j&1?-16384:16383):trial<12?(int32_t)(next()%3u)-1:(int32_t)(next()%32768u)-16384;
            oracle+=(int64_t)coef[j]*x;
        }
        bool narrow=wide_lpc_narrow(coef,n,w,0);
        assert(!wide_lpc_narrow(coef,n,w,-1));
        assert(wide_lpc_dot(pcm,side,n,coef,n,narrow,w)==oracle);
        if(w<=32)assert(wide_lpc_dot(pcm,NULL,n,coef,n,narrow,w)==oracle);
        if(narrow){assert(oracle>=INT32_MIN&&oracle<=INT32_MAX);nar++;}
        count++;
    }
    unsigned shifts=0;
    for(int shift=-16;shift<=15;shift++)for(unsigned width=1;width<=33;width++){
        const int64_t lim=INT64_C(1)<<(width-1);
        for(unsigned k=0;k<64;k++){
            int64_t p=k<8? (int64_t[]){0,1,-1,INT64_C(8589934592),-INT64_C(8589934592),INT64_C(2251799813685248),-INT64_C(2251799813685248),INT32_MIN}[k]:
                       (int64_t)(int32_t)next()*(k%3==0?65536:1);
            int32_t residual=k==0?INT32_MIN:k==1?INT32_MAX:(int32_t)next();
            __int128 expected=shift>=0?(__int128)(p>>shift):(__int128)p*((__int128)1<<-shift);
            expected+=residual;
            bool legal=expected>=-lim&&expected<lim;
            int64_t a=p;bool ok=wide_shift_predictor(&a,shift);
            if(ok){a+=residual;assert(fits(a,width)==legal);if(legal)assert(a==expected);}
            else assert(!legal);
            shifts++;
        }
    }
    printf("PASS %u shifted predictor and residual range cases\n",shifts);
    flac_decoder d={0};int32_t l,r;int64_t diff;
    d.sample[0]=&l;d.sample[1]=&r;d.wide_side=&diff;d.info.channels=2;
    for(unsigned i=0;i<100000;i++){
        int32_t a=(int32_t)next(),b=(int32_t)next();
        if(i==0){a=INT32_MIN;b=INT32_MAX;}if(i==1){a=INT32_MAX;b=INT32_MIN;}
        diff=(int64_t)a-b;l=(int32_t)(((int64_t)a+b)>>1);r=0;
        assert(wide_stereo(&d,10,0,1)&&l==a&&r==b);
    }
    l=INT32_MAX;diff=1;assert(!wide_stereo(&d,10,0,1));
    printf("PASS %u LPC bounds/dot cases (%u narrow), 100000 exact mid-side pairs, invalid range rejection\n",count,nar);
    return 0;
}
