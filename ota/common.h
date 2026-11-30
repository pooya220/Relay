#ifndef MAXA_OTA_COMMON_H
#define MAXA_OTA_COMMON_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Experimental layout: STM32F103CBT6, W25Q64 (8 MiB).
 * Existing web [0,0xF0000) and logs [0xF0000,0xF8000) stay untouched.
 * All external writes are sector/page bounded by the caller.
 */
#define STAGE0_ADDR 0x08000000u
#define STAGE1_ADDR 0x08001000u
#define STAGE1_MAX  0x3000u
#define APP_ADDR    0x08004000u
#define APP_MAX     0x1B000u
#define CONFIG_ADDR 0x0801F000u
#define META_A      0x0F8000u
#define META_B      0x0F9000u
#define SLOT_SIZE   0x40000u
#define SLOT_DATA   0x1000u
#define FACTORY_SLOT 3u
#define BOOT_SLOT   0x200000u
#define IMG_MAGIC   0x31474D49u
#define META_MAGIC  0x3141544Du
#define FORMAT      1u
#define BOARD_ID    0x4D584101u
#define MAX_TRIES   3u
enum { STABLE=0, PENDING=1, TRIAL=2 };
typedef struct {
  uint32_t magic, format, board, target, length, version, crc, header_crc;
} Image;
typedef struct {
  uint32_t magic, format, generation, state, main_slot, backup_slot,
           update_slot, tries, crc;
} Meta;
typedef struct {
  int (*read)(uint32_t,void*,size_t);
  int (*erase)(uint32_t); /* aligned 4 KiB sector */
  int (*write)(uint32_t,const void*,size_t); /* splits pages */
} FlashOps;
static inline uint32_t crc_feed(uint32_t c,const void *ptr,size_t n) {
  const uint8_t *p=(const uint8_t*)ptr;
  while(n--) { c^=*p++; for(unsigned i=0;i<8;i++) c=(c>>1)^((0u-(c&1u))&0xEDB88320u); }
  return c;
}
static inline uint32_t crc32(const void *p,size_t n) { return ~crc_feed(~0u,p,n); }
static inline uint32_t slot_addr(uint32_t s) { return 0x100000u+s*SLOT_SIZE; }
static inline int image_header_ok(const Image *h,uint32_t target,uint32_t max) {
  return h->magic==IMG_MAGIC && h->format==FORMAT && h->board==BOARD_ID &&
    h->target==target && h->length>=8 && h->length<=max &&
    h->header_crc==crc32(h,offsetof(Image,header_crc));
}
static inline int image_check(const FlashOps *f,uint32_t base,uint32_t target,uint32_t max,Image *h) {
  uint8_t b[128]; uint32_t c=~0u;
  if(!f->read(base,h,sizeof *h)||!image_header_ok(h,target,max))return 0;
  for(uint32_t i=0;i<h->length;) {
    uint32_t n=h->length-i; if(n>sizeof b)n=sizeof b;
    if(!f->read(base+SLOT_DATA+i,b,n))return 0;
    c=crc_feed(c,b,n); i+=n;
  }
  return ~c==h->crc;
}
static inline int meta_ok(const Meta *m) {
  return m->magic==META_MAGIC && m->format==FORMAT && m->state<=TRIAL &&
    m->main_slot<3 && m->backup_slot<3 && m->update_slot<3 &&
    m->main_slot!=m->backup_slot && m->main_slot!=m->update_slot &&
    m->backup_slot!=m->update_slot && m->tries<=MAX_TRIES &&
    m->crc==crc32(m,offsetof(Meta,crc));
}
static inline int meta_load(const FlashOps *f,Meta *m,uint32_t *bank) {
  Meta a,b; int va=f->read(META_A,&a,sizeof a)&&meta_ok(&a);
  int vb=f->read(META_B,&b,sizeof b)&&meta_ok(&b);
  if(!va&&!vb)return 0;
  if(va&&(!vb||(int32_t)(a.generation-b.generation)>0)){*m=a;*bank=META_A;}
  else {*m=b;*bank=META_B;} return 1;
}
static inline int meta_save(const FlashOps *f,Meta *m,uint32_t bank) {
  uint32_t dst=bank==META_A?META_B:META_A; Meta verify;
  m->generation++; m->crc=crc32(m,offsetof(Meta,crc));
  if(!f->erase(dst)||!f->write(dst,m,offsetof(Meta,crc))||
      !f->write(dst+offsetof(Meta,crc),&m->crc,4)||
      !f->read(dst,&verify,sizeof verify)||!meta_ok(&verify)||
      memcmp(m,&verify,sizeof verify))return 0;
  return 1;
}
static inline int vector_ok(uint32_t sp,uint32_t pc,uint32_t base,uint32_t len) {
  return sp>0x20000000u && sp<=0x20005000u && !(sp&7u) &&
    (pc&1u) && (pc&~1u)>=base && (pc&~1u)<base+len;
}
#endif
