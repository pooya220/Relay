#ifndef MAXA_RELAY_OTA_H
#define MAXA_RELAY_OTA_H
#include "common.h"

/* Call from a single application task; do not interleave with W25 log writes.
 * Caller must authenticate and authorize uploads and enforce CSRF protection.
 * BENCH ONLY: CRC checks detect corruption, not hostile firmware.
 * Wire format: Image header (32 bytes), followed by exactly length raw bytes.
 */
#ifdef MAXA_INSECURE_BENCH
class RelayOTA {
  const FlashOps *f;
  Meta m; Image h; uint32_t bank, base, received, crc;
  bool active=false;
public:
  explicit RelayOTA(const FlashOps &ops):f(&ops){}
  void abort(){active=false;}
  bool begin(const Image &header) {
    if(active||!image_header_ok(&header,APP_ADDR,APP_MAX)||
      !meta_load(f,&m,&bank)||m.state!=STABLE)return false;
    Image main,backup;
    // Keep at least one independently verified confirmed image throughout upload.
    if(!image_check(f,slot_addr(m.main_slot),APP_ADDR,APP_MAX,&main) &&
       !image_check(f,slot_addr(m.backup_slot),APP_ADDR,APP_MAX,&backup))return false;
    h=header;base=slot_addr(m.update_slot);received=0;crc=~0u;
    uint32_t end=SLOT_DATA+((h.length+4095u)&~4095u);
    for(uint32_t off=0;off<end;off+=4096)if(!f->erase(base+off))return false;
    active=true;return true;
  }
  bool append(const void *p,size_t n) {
    if(!active||n>h.length-received){abort();return false;}
    if(!f->write(base+SLOT_DATA+received,p,n)){abort();return false;}
    crc=crc_feed(crc,p,n);received+=(uint32_t)n;return true;
  }
  bool finish() {
    if(!active||received!=h.length||~crc!=h.crc){abort();return false;}
    active=false; uint32_t v[2]; Image check;
    if(!f->read(base+SLOT_DATA,v,sizeof v)||!vector_ok(v[0],v[1],APP_ADDR,h.length))return false;
    // Header is committed last; PENDING is recorded only after complete readback.
    if(!f->write(base,&h,sizeof h)||!image_check(f,base,APP_ADDR,APP_MAX,&check))return false;
    Meta latest;uint32_t b;
    if(!meta_load(f,&latest,&b)||latest.generation!=m.generation||latest.state!=STABLE)return false;
    latest.state=PENDING;latest.tries=0;
    return meta_save(f,&latest,b);
  }
  // Call ONLY after application self-tests have passed and core services are usable.
  bool confirm(uint32_t running_crc) {
    Meta latest;uint32_t b;Image check;
    if(!meta_load(f,&latest,&b))return false;
    if(latest.state==STABLE)return true;
    if(latest.state!=TRIAL||!image_check(f,slot_addr(latest.update_slot),APP_ADDR,APP_MAX,&check)||
        check.crc!=running_crc)return false;
    uint32_t spare=latest.backup_slot;
    latest.backup_slot=latest.main_slot;latest.main_slot=latest.update_slot;latest.update_slot=spare;
    latest.state=STABLE;latest.tries=0;
    return meta_save(f,&latest,b);
  }
  bool trialImage(Image &out) {
    Meta latest;uint32_t b;
    return meta_load(f,&latest,&b)&&latest.state==TRIAL&&
      image_check(f,slot_addr(latest.update_slot),APP_ADDR,APP_MAX,&out);
  }
};
#endif
#endif
