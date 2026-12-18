#include <assert.h>
#include <stdio.h>
#include "input_i2c_plan.h"
int main(void){
    myy_i2c_plan p;
    assert(!myy_i2c_read_plan(0x30,0,1,&p));assert(!myy_i2c_read_plan(0x15,0,0,&p));assert(!myy_i2c_read_plan(0x15,0,16,&p));
    for(unsigned a=0;a<2;a++)for(unsigned n=1;n<=15;n++){
        unsigned addr=a?0x34:0x15;assert(myy_i2c_read_plan(addr,0x49,n,&p));
        assert(p.tx[0]==addr*2&&p.tx[1]==0x49&&p.tx[2]==addr*2+1);
        assert(p.cmd[0]==0x3000&&p.cmd[1]==0x902&&p.cmd[2]==0x3000&&p.cmd[3]==0x901);
        assert(p.stop==(n==1?5u:6u));assert(p.cmd[p.stop]==0x1000);assert(p.cmd[p.stop-1]==0x1c01);
        if(n>1)assert(p.cmd[4]==0x1800+n-1);
        for(unsigned i=p.stop+1;i<8;i++)assert(p.cmd[i]==0x2000);
        assert(myy_i2c_result(0,0,1,0,n)==MYY_I2C_WAIT);
        assert(myy_i2c_result(MYY_I2C_COMPLETE,1,0,n,n)==MYY_I2C_OK);
        assert(myy_i2c_result(MYY_I2C_COMPLETE,0,0,n,n)==MYY_I2C_WAIT);
        assert(myy_i2c_result(MYY_I2C_COMPLETE,1,1,n,n)==MYY_I2C_WAIT);
        assert(myy_i2c_result(MYY_I2C_COMPLETE,1,0,n-1,n)==MYY_I2C_ERR_DATA);
        assert(myy_i2c_result(MYY_I2C_COMPLETE|MYY_I2C_NACK,1,0,n,n)==MYY_I2C_ERR_NACK);
        assert(myy_i2c_result(MYY_I2C_TIMEOUT,0,1,0,n)==MYY_I2C_ERR_TIMEOUT);
        assert(myy_i2c_result(MYY_I2C_ARB,0,1,0,n)==MYY_I2C_ERR_ARB);
        assert(myy_i2c_result(MYY_I2C_FIFO_ERR,0,1,0,n)==MYY_I2C_ERR_FIFO);
    }
    puts("PASS input I2C S31 read command plan, final NACK, completion/error priority");
}
