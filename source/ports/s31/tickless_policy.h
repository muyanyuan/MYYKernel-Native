#ifndef MYY_TICKLESS_POLICY_H
#define MYY_TICKLESS_POLICY_H
#include <stdint.h>
#include <stdbool.h>
#define MYY_TICKLESS_RENDER_US 100000u
#define MYY_TICKLESS_MAX_US 100000u
#define MYY_TICKLESS_MIN_US 500u
#define MYY_TICKLESS_MASK52 ((UINT64_C(1)<<52)-1u)
static inline uint32_t myy_tickless_wait_us(uint32_t us,bool early,bool ipi){
    if(early)return ipi?MYY_TICKLESS_RENDER_US:0u;
    return us<MYY_TICKLESS_MIN_US?MYY_TICKLESS_MIN_US:us>MYY_TICKLESS_MAX_US?MYY_TICKLESS_MAX_US:us;
}
static inline uint64_t myy_tickless_target(uint64_t now,uint32_t us){return (now+16ull*us)&MYY_TICKLESS_MASK52;}
#endif
