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
static void key(unsigned k){static const unsigned x[]={180,510,840,180,292,404,656,792,928};unsigned y=k<3?425:500;touch(x[k],y,1);touch(x[k],y,0);}
static void clear_tx(void){tx_used=0;tx_log[0]=0;}
static void advance(uint32_t ms){ticks+=ms;hmi_app_task();}
static int haspic(unsigned x,unsigned y,unsigned id){char s[64];sprintf(s,"pic %u,%u,%u",x,y,id);return strstr(tx_log,s)!=NULL;}
int main(void){
 hmi_app_init();advance(50);CHECK(haspic(48,164,UI_STATE_IDLE));CHECK(haspic(32,556,UI_MSG_READY));
 CHECK(key_at(32,395)==0 && key_at(335,454)==0 && key_at(336,425)==-1);
 CHECK(key_at(128,478)==3 && key_at(232,500)==-1 && key_at(992,500)==-1 && key_at(928,522)==-1);
 key(1);advance(50);CHECK(model.state==DEMO_FAILED && model.error==DEMO_ERROR_NEED_LENGTH);CHECK(haspic(32,556,UI_MSG_NEED_LENGTH));
 clear_tx();touch(180,425,1);CHECK(model.state==DEMO_FAILED);touch(180,425,0);CHECK(model.state==DEMO_DETECTING);
 advance(50);CHECK(haspic(48,164,UI_STATE_BUSY));CHECK(haspic(48,274,UI_LENGTH_EMPTY));
 key(4);key(1);CHECK(model.scenario==DEMO_SUCCESS && model.operation==DEMO_OP_LENGTH);
 advance(1150);CHECK(model.length_valid && model.state==DEMO_HOLD);CHECK(haspic(48,274,UI_LENGTH_1500));CHECK(haspic(376,164,UI_TYPE_OPEN));
 clear_tx();key(1);advance(1200);CHECK(model.load_valid && model.result_load==DEMO_LOAD_R);CHECK(haspic(376,274,UI_VALUE_R));
 key(7);key(1);advance(1200);CHECK(model.result_load==DEMO_LOAD_C);CHECK(haspic(376,274,UI_VALUE_C));
 key(8);key(1);advance(1200);CHECK(model.result_load==DEMO_LOAD_OPEN);CHECK(haspic(376,164,UI_TYPE_OPEN));
 key(4);key(1);clear_tx();advance(900);CHECK(model.state==DEMO_FAILED && !model.load_valid);CHECK(haspic(48,164,UI_STATE_FAIL));CHECK(haspic(376,274,UI_VALUE_EMPTY));
 key(5);key(0);clear_tx();advance(3999);CHECK(model.state==DEMO_DETECTING);advance(1);CHECK(model.state==DEMO_TIMED_OUT);advance(50);CHECK(haspic(48,164,UI_STATE_TIMEOUT));CHECK(haspic(32,556,UI_MSG_TIMEOUT));
 key(3);key(0);advance(1200);CHECK(model.state==DEMO_HOLD && model.length_valid);
 key(2);advance(1200);CHECK(model.calibration==DEMO_CAL_READY && !model.length_valid);CHECK(haspic(152,350,UI_PARAM_CAL));
 key(1);CHECK(model.error==DEMO_ERROR_NEED_LENGTH);
 key(0);HAL_UART_ErrorCallback(&screen_uart);clear_tx();advance(50);CHECK(model.error==DEMO_ERROR_UART && !need_rearm);CHECK(haspic(32,556,UI_MSG_UART));
 /* A press without matching release and drag between controls cannot start a job. */
 touch(180,425,0);CHECK(model.state==DEMO_FAILED);touch(180,425,1);touch(510,425,0);CHECK(model.state==DEMO_FAILED);
 touch(0,0,1);touch(0,0,0);CHECK(model.state==DEMO_FAILED);
 touch(180,425,1);ticks+=10001;touch(180,425,0);CHECK(model.state==DEMO_FAILED);
 /* Truncated frame followed by a valid frame must recover without phantom actions. */
 feed(0x67);feed(0);advance(101);feed(0x11);hmi_app_task();key(0);CHECK(model.state==DEMO_DETECTING);advance(1200);
 clear_tx();advance(2000);CHECK(strstr(tx_log,"sendxy=1")!=NULL);CHECK(haspic(48,274,UI_LENGTH_1500));
 key(0);{unsigned i;for(i=0;i<400;++i)feed(0x11);}hmi_app_task();CHECK(rx_overflows>0 && model.error==DEMO_ERROR_UART && !packet_used && pressed_key==-1);
 key(0);advance(1200);CHECK(model.length_valid && model.state==DEMO_HOLD);
 /* UART transmit failure stays dirty and is retried, rather than losing a result. */
 fail_tx=1;dirty=1;advance(50);CHECK(dirty);fail_tx=0;advance(50);CHECK(!dirty);
 fail_rx=1;HAL_UART_ErrorCallback(&screen_uart);hmi_app_task();CHECK(need_rearm);hmi_app_task();CHECK(!need_rearm);
 printf("PASS: %u HMI checks; real coordinate frames -> mock model -> screen commands, errors and recovery.\n",checks);return 0;
}
