/* SPDX-License-Identifier: MIT */
#include "poweroff.h"
#include <assert.h>
#include <stdio.h>

typedef struct { unsigned order,reads,writes,blanks; int drain,read,write,blank; uint8_t before,request; } Fake;
static int drain(void *c) { Fake *f=c;assert(f->order++==0);return f->drain; }
static int read8(void *c,uint8_t reg,uint8_t *v) {
    Fake *f=c;assert(reg==0x32 && f->order++==1);++f->reads;*v=f->before;return f->read;
}
static int blank(void *c) { Fake *f=c;assert(f->order++==2);++f->blanks;return f->blank; }
static int write8(void *c,uint8_t reg,uint8_t v) {
    Fake *f=c;assert(reg==0x32 && f->order++==3);++f->writes;f->request=v;return f->write;
}
int main(void) {
    Fake f={.read=1,.write=1,.before=0x47};
    AhvPoweroffIO io={&f,drain,read8,write8,blank};AhvPoweroffResult r;
    assert(!ahv_poweroff_request(&io,&r));
    assert(f.order==4 && r.drained && r.backlight_off && r.requested);
    assert(f.request==0xc7 && r.off_before==0x47 && r.off_request==0xc7);
    f=(Fake){.drain=-17,.read=1,.write=1};
    assert(ahv_poweroff_request(&io,&r)==AHV_POWEROFF_DRAIN);
    assert(r.drain_status==-17 && !r.drained && !f.reads && !f.writes && !f.blanks);
    f=(Fake){.write=1};assert(ahv_poweroff_request(&io,&r)==AHV_POWEROFF_PMIC);
    assert(r.drained && !r.requested && !f.writes && !f.blanks);
    f=(Fake){.read=1,.write=1,.before=0x80};
    assert(ahv_poweroff_request(&io,&r)==AHV_POWEROFF_ALREADY_REQUESTED);
    assert(!f.writes && !f.blanks && !r.requested);
    f=(Fake){.read=1,.write=1,.blank=-1};
    assert(ahv_poweroff_request(&io,&r)==AHV_POWEROFF_BACKLIGHT);
    assert(!f.writes && !r.requested);
    f=(Fake){.read=1};assert(ahv_poweroff_request(&io,&r)==AHV_POWEROFF_PMIC);
    assert(r.drained && r.backlight_off && !r.requested && f.writes==1);
    assert(ahv_poweroff_request(NULL,&r)==AHV_POWEROFF_ARGUMENT);
    assert(ahv_poweroff_request(&io,NULL)==AHV_POWEROFF_ARGUMENT);
    io.drain=NULL;assert(ahv_poweroff_request(&io,&r)==AHV_POWEROFF_ARGUMENT);
    puts("POWEROFF_REQUEST_SYNTHETIC_PASS");return 0;
}
