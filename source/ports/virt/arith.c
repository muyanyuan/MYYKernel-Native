#include <stdint.h>
/* Freestanding 64-bit unsigned division for RV32; no recursive divide. */
uint64_t __udivdi3(uint64_t n,uint64_t d){if(!d)return UINT64_MAX;uint64_t q=0,r=0;for(int i=63;i>=0;i--){uint64_t carry=r>>63;r=(r<<1)|((n>>i)&1u);if(carry||r>=d){r-=d;q|=UINT64_C(1)<<i;}}return q;}
uint64_t __umoddi3(uint64_t n,uint64_t d){return n-__udivdi3(n,d)*d;}
