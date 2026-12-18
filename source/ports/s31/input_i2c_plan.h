#ifndef MYY_INPUT_I2C_PLAN_H
#define MYY_INPUT_I2C_PLAN_H
#include <stdint.h>
#include <stdbool.h>
/* S31 command encoding (8 slots, 32-byte FIFO). Read-only register transaction. */
#define MYY_I2C_COMPLETE (1u<<7)
#define MYY_I2C_NACK (1u<<10)
#define MYY_I2C_TIMEOUT ((1u<<8)|(1u<<13)|(1u<<14))
#define MYY_I2C_ARB (1u<<5)
#define MYY_I2C_FIFO_ERR ((1u<<2)|(1u<<6)|(1u<<11)|(1u<<12))
enum { MYY_I2C_OK=0, MYY_I2C_WAIT=1, MYY_I2C_ERR_NACK=2, MYY_I2C_ERR_TIMEOUT=3, MYY_I2C_ERR_ARB=4, MYY_I2C_ERR_FIFO=5, MYY_I2C_ERR_BUSY=6, MYY_I2C_ERR_DATA=7 };
typedef struct {uint32_t cmd[8];uint8_t tx[3];unsigned stop;} myy_i2c_plan;
static inline bool myy_i2c_read_plan(uint8_t addr,uint8_t reg,unsigned n,myy_i2c_plan *p){
    if(!p||!n||n>15||(addr!=0x15&&addr!=0x34))return false;
    for(unsigned i=0;i<8;i++)p->cmd[i]=4u<<11; /* END in unused slots */
    p->tx[0]=(uint8_t)(addr<<1);p->tx[1]=reg;p->tx[2]=(uint8_t)((addr<<1)|1u);
    p->cmd[0]=6u<<11; p->cmd[1]=(1u<<11)|(1u<<8)|2u;
    p->cmd[2]=6u<<11; p->cmd[3]=(1u<<11)|(1u<<8)|1u;
    unsigned i=4;if(n>1)p->cmd[i++]=(3u<<11)|(n-1u); /* ACK all but final byte */
    p->cmd[i++]=(3u<<11)|(1u<<10)|1u; /* last byte NACK */
    p->stop=i;p->cmd[i]=2u<<11;return true;
}
static inline unsigned myy_i2c_result(uint32_t raw,bool stop_done,bool busy,unsigned rx,unsigned n){
    if(raw&MYY_I2C_NACK)return MYY_I2C_ERR_NACK;
    if(raw&MYY_I2C_TIMEOUT)return MYY_I2C_ERR_TIMEOUT;
    if(raw&MYY_I2C_ARB)return MYY_I2C_ERR_ARB;
    if(raw&MYY_I2C_FIFO_ERR)return MYY_I2C_ERR_FIFO;
    if(!(raw&MYY_I2C_COMPLETE)||!stop_done||busy)return MYY_I2C_WAIT;
    return rx==n?MYY_I2C_OK:MYY_I2C_ERR_DATA;
}
#endif
