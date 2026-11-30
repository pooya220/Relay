#ifndef MAXA_W25_ARDUINO_H
#define MAXA_W25_ARDUINO_H
#include <Arduino.h>
#include <SPI.h>
#include "common.h"
/* Adapter reuses Relay.ino's initialized SPI2 instance and existing PB12 CS.
 * Single instance; no concurrent flash operations; no chip erase.
 */
class W25Arduino {
  SPIClass &spi; uint32_t cs;
  static W25Arduino *&instance(){static W25Arduino *p=nullptr;return p;}
  void sel(){spi.beginTransaction(SPISettings(8000000,MSBFIRST,SPI_MODE0));digitalWrite(cs,LOW);}
  void des(){digitalWrite(cs,HIGH);spi.endTransaction();}
  void addr(uint32_t a){spi.transfer(a>>16);spi.transfer(a>>8);spi.transfer(a);}
  bool ready(uint32_t ms=1000){
    uint32_t start=millis();
    do{sel();spi.transfer(5);uint8_t s=spi.transfer(0);des();if(!(s&1))return true;yield();}
    while(millis()-start<ms);return false;
  }
  bool enable(){sel();spi.transfer(6);des();sel();spi.transfer(5);uint8_t s=spi.transfer(0);des();return s&2;}
  bool writable(uint32_t a,size_t n){
    if(!n)return false;
    if(a>=META_A&&a<META_A+4096&&n<=META_A+4096-a)return true;
    if(a>=META_B&&a<META_B+4096&&n<=META_B+4096-a)return true;
    Meta m;uint32_t bank;FlashOps o=ops();
    if(!meta_load(&o,&m,&bank)||m.state!=STABLE)return false;
    uint32_t base=slot_addr(m.update_slot);
    return a>=base&&a<base+SLOT_SIZE&&n<=base+SLOT_SIZE-a;
  }
  int read(uint32_t a,void *p,size_t n){
    if(a>=0x800000u||n>0x800000u-a||!ready())return 0;
    sel();spi.transfer(3);addr(a);uint8_t *b=(uint8_t*)p;while(n--)*b++=spi.transfer(0);des();return 1;
  }
  int erase(uint32_t a){
    if((a&4095)||!writable(a,4096)||!ready()||!enable())return 0;
    sel();spi.transfer(0x20);addr(a);des();return ready(3000);
  }
  int write(uint32_t a,const void *p,size_t n){
    if(!writable(a,n))return 0;
    const uint8_t *b=(const uint8_t*)p;
    while(n){size_t k=256-(a&255);if(k>n)k=n;
      if(!ready()||!enable())return 0;
      sel();spi.transfer(2);addr(a);for(size_t i=0;i<k;i++)spi.transfer(b[i]);des();
      if(!ready())return 0;a+=k;b+=k;n-=k;}
    return 1;
  }
  static int rd(uint32_t a,void *p,size_t n){return instance()&&instance()->read(a,p,n);}
  static int er(uint32_t a){return instance()&&instance()->erase(a);}
  static int wr(uint32_t a,const void *p,size_t n){return instance()&&instance()->write(a,p,n);}
public:
  W25Arduino(SPIClass &bus,uint32_t pin):spi(bus),cs(pin){instance()=this;}
  FlashOps ops(){return FlashOps{rd,er,wr};}
  bool supported(){sel();spi.transfer(0x9F);uint8_t a=spi.transfer(0),b=spi.transfer(0),c=spi.transfer(0);des();return a==0xEF&&b==0x40&&c==0x17;}
};
#endif
