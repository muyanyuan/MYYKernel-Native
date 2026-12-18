#ifndef MYY_HIRES_QUALIFICATION_H
#define MYY_HIRES_QUALIFICATION_H
#include <stdint.h>
#include <stdbool.h>
/* Stopped-session audit only. This never authorizes analog output. */
enum {MYQ_UNVERIFIED,MYQ_PASS,MYQ_CANCEL,MYQ_FAIL};
enum {MYQ_COVERAGE=1u,MYQ_CRC=2u,MYQ_IO=4u,MYQ_ACCOUNT=8u,
      MYQ_LENGTH=16u,MYQ_MD5=32u,MYQ_TRAILING=64u,MYQ_PACE=128u};
typedef struct {
    uint64_t expected,offset,decoded,produced,retired,trailing;
    uint32_t completed,verified,core1,assist,tail;
    unsigned md5,result,crc_bad,underrun;
    bool crc_equal,error,owner_ok,rate_ok;
} myy_hires_audit;
static inline unsigned myy_hires_qualify(const myy_hires_audit *a,unsigned *faults){
    unsigned f=0;
    if(!a->owner_ok||a->verified!=a->completed||
       (uint64_t)a->core1+a->assist+a->tail!=a->completed)f|=MYQ_COVERAGE;
    if(!a->crc_equal||a->crc_bad)f|=MYQ_CRC;
    if(a->underrun||a->error)f|=MYQ_IO;
    if(a->offset>a->decoded||a->decoded>a->expected||
       a->decoded-a->offset!=a->produced||a->retired>a->produced)f|=MYQ_ACCOUNT;
    if(a->md5==3u)f|=MYQ_MD5;
    if(a->result==2u){
        if(!a->expected||a->decoded!=a->expected||a->retired!=a->produced)f|=MYQ_LENGTH;
        if(a->trailing)f|=MYQ_TRAILING;
        if(!a->rate_ok)f|=MYQ_PACE;
        if(!a->offset&&a->md5==1u)f|=MYQ_MD5;
    }
    *faults=f;
    if(f||a->result==3u||a->result==5u)return MYQ_FAIL;
    if(a->result==4u)return MYQ_CANCEL;
    if(a->result==2u&&!a->offset&&a->md5==2u)return MYQ_PASS;
    return MYQ_UNVERIFIED;
}
static inline const char *myy_hires_qual_name(unsigned q){
    return q==MYQ_PASS?"PASS":q==MYQ_CANCEL?"CANCEL":q==MYQ_FAIL?"FAIL":"UNVERIFIED";
}
#endif
