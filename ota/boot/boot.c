/* Bare-metal experimental bootloader; no vendor ROM boot invocation.
 * Build twice: STAGE0 (immutable recovery root) and STAGE1 (application manager).
 * CRC is NOT authentication. Bench use only until signed image verification exists.
 */
#ifndef MAXA_INSECURE_BENCH
#error Explicit MAXA_INSECURE_BENCH required; production signing is not implemented
#endif
#include "../common.h"
#define R(a) (*(volatile uint32_t*)(uintptr_t)(a))
#define RCC 0x40021000u
#define GPIOA 0x40010800u
#define GPIOB 0x40010C00u
#define SPI2 0x40003800u
#define FLASH 0x40022000u
#define IWDG 0x40003000u
static void feed(void){R(IWDG)=0xAAAA;}
static void stop(void){for(;;){}}
static void pins(void){
  R(RCC+0x18)|=(1u<<2)|(1u<<3);
  R(GPIOA+0x10)=3u; /* active-low relays OFF, latch before output mode */
  R(GPIOA)=(R(GPIOA)&~0xFFu)|0x22u;
  R(GPIOB+0x10)=1u<<12;
  /* PB12 output, PB13/PB15 alternate push-pull, PB14 input floating */
  R(GPIOB+4)=(R(GPIOB+4)&0x0000FFFFu)|0xB4B20000u;
  R(RCC+0x1C)|=1u<<14;
  R(SPI2)=0x031Cu; /* master, software NSS, /16, CPOL=CPHA=0 */
  R(SPI2)|=1u<<6;
}
static void select(void){R(GPIOB+0x10)=1u<<28;}
static void deselect(void){while(R(SPI2+8)&0x80u){} R(GPIOB+0x10)=1u<<12;}
static uint8_t xfer(uint8_t v){
  while(!(R(SPI2+8)&2u)){} R(SPI2+12)=v;
  while(!(R(SPI2+8)&1u)){} return (uint8_t)R(SPI2+12);
}
static void address(uint32_t a){xfer(a>>16);xfer(a>>8);xfer(a);}
static int jedec(void){select();xfer(0x9F);uint8_t a=xfer(0),b=xfer(0),c=xfer(0);deselect();return a==0xEF&&b==0x40&&c==0x17;}
static int ready(void){
  for(uint32_t t=0;t<2000000u;t++){select();xfer(5);uint8_t s=xfer(0);deselect();if(!(s&1))return 1;feed();}
  return 0;
}
static void enable_write(void){select();xfer(6);deselect();}
static int read_ext(uint32_t a,void *p,size_t n){
  if(a>=0x800000u||n>0x800000u-a||!ready())return 0;
  select();xfer(3);address(a);uint8_t *b=p;while(n--)*b++=xfer(0);deselect();return 1;
}
static int erase_ext(uint32_t a){
  if((a&4095u)||!(a==META_A||a==META_B)||!ready())return 0;
  enable_write();select();xfer(0x20);address(a);deselect();return ready();
}
static int write_ext(uint32_t a,const void *p,size_t n){
  if(!((a>=META_A&&a<META_A+4096&&n<=META_A+4096-a)||
       (a>=META_B&&a<META_B+4096&&n<=META_B+4096-a)))return 0;
  const uint8_t *b=p;
  while(n){size_t k=256-(a&255);if(k>n)k=n;if(!ready())return 0;
    enable_write();select();xfer(2);address(a);for(size_t i=0;i<k;i++)xfer(b[i]);deselect();
    if(!ready())return 0;a+=k;b+=k;n-=k;}
  return 1;
}
static const FlashOps ext={read_ext,erase_ext,write_ext};
static int flash_wait(void){
  uint32_t t=10000000u;while((R(FLASH+12)&1u)&&--t)feed();
  return t&&!(R(FLASH+12)&0x14u);
}
static int internal_matches(const Image *h){
  uint32_t *v=(uint32_t*)(uintptr_t)h->target;
  return vector_ok(v[0],v[1],h->target,h->length)&&crc32(v,h->length)==h->crc;
}
static int install(uint32_t base,uint32_t target,uint32_t max,Image *h){
  if(!image_check(&ext,base,target,max,h))return 0;
  uint32_t v[2];if(!read_ext(base+SLOT_DATA,v,sizeof v)||!vector_ok(v[0],v[1],target,h->length))return 0;
  if(internal_matches(h))return 1;
  if(R(FLASH+16)&0x80u){R(FLASH+4)=0x45670123;R(FLASH+4)=0xCDEF89AB;}
  if(R(FLASH+16)&0x80u)return 0;
  int ok=1;
  for(uint32_t off=0;off<max&&ok;off+=1024){
    R(FLASH+12)=0x34;R(FLASH+16)=2;R(FLASH+20)=target+off;R(FLASH+16)|=0x40;
    ok=flash_wait();R(FLASH+16)=0;
    uint8_t b[128];
    for(uint32_t k=0;k<1024&&off+k<h->length&&ok;k+=sizeof b){
      uint32_t n=h->length-off-k;if(n>sizeof b)n=sizeof b;
      memset(b,0xFF,sizeof b);ok=read_ext(base+SLOT_DATA+off+k,b,n);
      for(uint32_t i=0;i<n&&ok;i+=2){
        uint16_t w=(uint16_t)b[i]|((uint16_t)b[i+1]<<8);
        if(w==0xFFFF)continue;
        R(FLASH+12)=0x34;R(FLASH+16)=1;
        *(volatile uint16_t*)(uintptr_t)(target+off+k+i)=w;
        ok=flash_wait();R(FLASH+16)=0;
      }
    }
    feed();
  }
  R(FLASH+16)=0x80;return ok&&internal_matches(h);
}
__attribute__((noreturn,naked)) static void jump_raw(uint32_t sp,uint32_t pc){
  __asm volatile("msr msp,r0\n bx r1");
}
static void jump(uint32_t base){
  uint32_t *v=(uint32_t*)(uintptr_t)base;
  __asm volatile("cpsid i");
  R(0xE000E010u)=0; R(0xE000E180u)=~0u; R(0xE000E184u)=~0u;
  R(0xE000E280u)=~0u; R(0xE000E284u)=~0u;
  R(0xE000ED08u)=base;
  __asm volatile("dsb\n isb\n cpsie i");
  jump_raw(v[0],v[1]);
}
static void watchdog(void){
  R(IWDG)=0x5555; R(IWDG+4)=6;R(IWDG+8)=0xFFF;
  while(R(IWDG+12)){} feed(); R(IWDG)=0xCCCC;
}
static void reset(void){R(0xE000ED0Cu)=0x05FA0004u;for(;;){}}
static int restore(uint32_t slot,Image *h){return install(slot_addr(slot),APP_ADDR,APP_MAX,h);}
static void run(void){
  pins(); if(!jedec())stop(); Image h;
#ifdef STAGE0
  /* The provisioned recovery image is authoritative; stage1 updates disabled. */
  if(!install(BOOT_SLOT,STAGE1_ADDR,STAGE1_MAX,&h))stop();
  jump(STAGE1_ADDR);
#else
  Meta m;uint32_t bank;
  if(!meta_load(&ext,&m,&bank)){if(restore(FACTORY_SLOT,&h))jump(APP_ADDR);stop();}
  if(m.state==PENDING){
    if(restore(m.update_slot,&h)){m.state=TRIAL;m.tries=0;}
    else {m.state=STABLE;m.tries=0;}
    if(!meta_save(&ext,&m,bank))stop();
    reset();
  }
  if(m.state==TRIAL){
    if(m.tries<MAX_TRIES&&restore(m.update_slot,&h)){
      ++m.tries;if(!meta_save(&ext,&m,bank))stop();watchdog();jump(APP_ADDR);
    }
    m.state=STABLE;m.tries=0;
    if(!meta_save(&ext,&m,bank))stop();
    reset();
  }
  if(restore(m.main_slot,&h))jump(APP_ADDR);
  if(restore(m.backup_slot,&h)){
    uint32_t old=m.main_slot;m.main_slot=m.backup_slot;m.backup_slot=old;
    if(!meta_save(&ext,&m,bank))stop();jump(APP_ADDR);
  }
  if(restore(FACTORY_SLOT,&h))jump(APP_ADDR);
  stop();
#endif
}
extern uint32_t _sidata,_sdata,_edata,_sbss,_ebss,_estack;
void Reset_Handler(void){
  uint32_t *s=&_sidata,*d=&_sdata;while(d<&_edata)*d++=*s++;
  for(d=&_sbss;d<&_ebss;)*d++=0;
  run();stop();
}
__attribute__((section(".isr_vector"),used))
const uintptr_t vectors[16]={(uintptr_t)&_estack,(uintptr_t)Reset_Handler,
 (uintptr_t)stop,(uintptr_t)stop,(uintptr_t)stop,(uintptr_t)stop,(uintptr_t)stop,
 0,0,0,0,(uintptr_t)stop,(uintptr_t)stop,0,(uintptr_t)stop,(uintptr_t)stop};
