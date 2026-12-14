#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "../User/hmi_app.c"
static uint32_t ticks;
static char tx_log[131072];static size_t tx_used;static unsigned checks;
static int fail_tx,fail_rx;
uint32_t HAL_GetTick(void){return ticks;}
void HAL_GPIO_WritePin(void*p,uint32_t n,GPIO_PinState s){(void)p;(void)n;(void)s;}
void HAL_GPIO_Init(void*p,GPIO_InitTypeDef*g){(void)p;assert(g->Pull==GPIO_NOPULL);}
int HAL_UART_Init(UART_HandleTypeDef*u){assert(u->Init.BaudRate==115200);return HAL_OK;}
int HAL_UART_Receive_IT(UART_HandleTypeDef*u,uint8_t*p,uint16_t n){(void)u;(void)p;(void)n;if(fail_rx){fail_rx=0;return 1;}return HAL_OK;}
int HAL_UART_Transmit(UART_HandleTypeDef*u,uint8_t*p,uint16_t n,uint32_t t){(void)u;(void)t;if(fail_tx)return 1;if(tx_used+n<sizeof(tx_log)){memcpy(tx_log+tx_used,p,n);tx_used+=n;tx_log[tx_used]=0;}return HAL_OK;}
void HAL_NVIC_SetPriority(int a,int b,int c){(void)a;(void)b;(void)c;}
void HAL_NVIC_EnableIRQ(int a){(void)a;}
void HAL_NVIC_DisableIRQ(int a){(void)a;}
void HAL_UART_IRQHandler(UART_HandleTypeDef*u){(void)u;}
void HAL_UART_AbortReceive(UART_HandleTypeDef*u){(void)u;}
#define CHECK(e) do{assert(e);++checks;}while(0)
static void feed(uint8_t b){rx_byte=b;hmi_app_rx_complete(&screen_uart);}
static void touch(unsigned x,unsigned y,unsigned event){uint8_t b[]={0x67,x>>8,x&255,y>>8,y&255,event,255,255,255};unsigned i;for(i=0;i<sizeof(b);++i)feed(b[i]);hmi_app_task();}

#include "../User/tdc_gp22_port.h"
#include "../User/fpga_spi_port.h"
static int offline, bad_tdc, ready, output, cannot_stop, en, dropped;
static uint32_t test_reg, sample;
static int frame(void *ctx,const uint8_t *tx,uint8_t *rx,uint16_t len)
{
    uint32_t v=fpga_spi_parse_u32_be(tx);
    (void)ctx;assert(len==6);
    if(offline){memset(rx,255,len);return 0;}
    if(tx[0]==0x81)test_reg=v;
    if(tx[0]==0x83 && !(cannot_stop && !v) && !(dropped && v))output=v;
    v=tx[0]==0 ? FPGA_SPI_WHO_AM_I_VAL : tx[0]==1 ? test_reg : tx[0]==2 ? (1U|((unsigned)output<<1)) : (unsigned)output;
    return fpga_spi_build_frame(0,0,v,rx);
}
int fpga_spi_port_init(FpgaSpiLink *f){FpgaSpiBus b={0,frame,0};return fpga_spi_init(f,&b);}
static uint8_t intn(void *p){(void)p;return !ready;}
static uint32_t tick(void *p){(void)p;return ticks;}
static void gate(void *p,uint8_t v){(void)p;en=v;}
int tdc_gp22_port_init(TdcGp22 *t,const TdcGp22Config *c)
{
    (void)c;t->bus.read_intn=intn;t->bus.get_tick_ms=tick;t->bus.set_en_start=gate;
    en=1;t->initialized=!bad_tdc;return bad_tdc?-3:0;
}
int tdc_gp22_arm(TdcGp22 *t){(void)t;return 0;}
int tdc_gp22_wait_and_read(TdcGp22 *t,uint32_t ms,TdcGp22Result *r){
    (void)t;(void)ms;memset(r,0,sizeof(*r));r->hits_ch1=1;r->tof_ps=sample;return sample?0:-5;
}
static void key(unsigned i){touch(180+328*i,485,1);touch(180+328*i,485,0);}
static void advance(unsigned ms){ticks+=ms;hmi_app_task();}
static void clear_tx(void){tx_used=0;tx_log[0]=0;}
int main(void)
{
    unsigned i;
    meter_init();hmi_app_init();advance(51);
    CHECK(!output && !en && strstr(tx_log,"tLen.txt=\"-- cm\""));
    CHECK(key_at(32,448)==0 && key_at(335,523)==0 && key_at(336,448)==-1);
    CHECK(key_at(992,523)==-1 && key_at(800,524)==-1 && key_at(510,425)==-1);
    key(1);CHECK(meter.state==M_NEED_LENGTH);key(2);CHECK(meter.state==M_CAL_PENDING);
    touch(180,485,1);touch(550,485,0);CHECK(!output);
    feed(0x67);feed(0);advance(101);feed(0x11);hmi_app_task();
    key(0);CHECK(meter.state==M_BUSY && en && output && strstr(tx_log,captions[M_BUSY][0]));
    key(1);key(2);CHECK(meter.state==M_BUSY);
    ready=1;
    for(i=0;i<64;i++){sample=i<8?10000:i>54?300000:240530;advance(1);}
    CHECK(meter.state==M_DONE && meter.count==64 && !output && !en);
    CHECK(meter.time_ps==240530 && meter.length_mm==24053);
    clear_tx();advance(400);
    CHECK(strstr(tx_log,"tLen.txt=\"2405.3 cm\"") && strstr(tx_log,"tTime.txt=\"240.530 ns\""));
    CHECK(strstr(tx_log,"tCount.txt=\"64\""));
    key(1);CHECK(meter.state==M_LOAD_PENDING && meter.time_ps);
    ready=0;clear_tx();key(0);CHECK(!meter.time_ps && strstr(tx_log,"tLen.txt=\"-- cm\""));
    advance(1200);CHECK(meter.state==M_TIMEOUT && !output && !en);
    ready=1;sample=0;key(0);advance(1);advance(1200);CHECK(meter.state==M_NO_HIT && !meter.time_ps);
    offline=1;key(0);CHECK(meter.state==M_FPGA && !output);offline=0;
    dropped=1;key(0);CHECK(meter.state==M_FPGA && !output && !en);dropped=0;
    bad_tdc=1;key(0);CHECK(meter.state==M_TDC && !output && !en);bad_tdc=0;
    ready=0;key(0);HAL_UART_ErrorCallback(&screen_uart);advance(1);CHECK(meter.state==M_UART && !output && !en);
    key(0);for(i=0;i<400;i++)feed(0x11);advance(1);CHECK(rx_overflows && !output && meter.state==M_UART);
    key(0);cannot_stop=1;advance(1200);CHECK(meter.state==M_STOP_UNKNOWN && output && !en);
    key(2);CHECK(meter.state==M_STOP_UNKNOWN);cannot_stop=0;advance(1000);CHECK(!output && meter.state==M_IDLE);
    ticks=0xffffff00U;key(0);advance(1201);CHECK(meter.state==M_TIMEOUT && !output);
    key(0);ready=1;sample=100000;for(i=0;i<7;i++)advance(1);
    advance(1200);CHECK(meter.state==M_NO_HIT && !meter.time_ps);
    key(0);for(i=0;i<8;i++)advance(1);advance(1200);CHECK(meter.state==M_DONE && meter.length_mm==10000);
    fail_tx=1;dirty=1;advance(400);CHECK(dirty);fail_tx=0;advance(51);CHECK(!dirty);
    fail_rx=1;HAL_UART_ErrorCallback(&screen_uart);advance(1);CHECK(need_rearm);advance(1);CHECK(!need_rearm);
    printf("PASS: %u display and acquisition checks (host only).\n",checks);
    return 0;
}
