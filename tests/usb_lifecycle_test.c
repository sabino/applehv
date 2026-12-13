/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include "lifecycle.h"
typedef struct {
    int object,loop,gate,parent,step,fail,remove_fail,started,attached,installed,added;
    int allocated,released;void *owned_loop;
} Fixture;
static int pass(Fixture *f) {return ++f->step!=f->fail;}
static void *object(void *v)
{Fixture *f=v;if(!pass(f))return 0;assert(!f->object);f->object=1;f->allocated++;return &f->object;}
static int initialize(void *v,void *p)
{Fixture *f=v;assert(p==&f->object && f->object);return pass(f);}
static void *loop(void *v)
{Fixture *f=v;if(!pass(f))return 0;f->loop=1;f->allocated++;return &f->loop;}
static int install(void *v,void *p,void *l)
{Fixture *f=v;assert(p==&f->object && l==&f->loop);if(!pass(f))return 0;f->installed=1;f->owned_loop=l;return 1;}
static void *gate(void *v,void *p)
{Fixture *f=v;assert(p==&f->object && f->installed);if(!pass(f))return 0;f->gate=1;f->allocated++;return &f->gate;}
static int add(void *v,void *l,void *g)
{Fixture *f=v;assert(l==&f->loop && g==&f->gate && f->owned_loop==l);if(!pass(f))return AHV_USB_IO;f->added=1;return 0;}
static int remove_event(void *v,void *l,void *g)
{Fixture *f=v;assert(l==&f->loop && g==&f->gate && f->added);if(f->remove_fail)return AHV_USB_IO;f->added=0;return 0;}
static int attach(void *v,void *p,void *parent)
{Fixture *f=v;assert(p==&f->object && parent==&f->parent);if(!pass(f))return 0;f->attached=1;return 1;}
static void detach(void *v,void *p,void *parent)
{Fixture *f=v;assert(p==&f->object && parent==&f->parent && f->attached && !f->started && !f->added);f->attached=0;}
static int start(void *v,void *p,void *parent)
{Fixture *f=v;assert(p==&f->object && parent==&f->parent && f->added && f->owned_loop && f->attached);if(!pass(f))return 0;f->started=1;return 1;}
static void stop(void *v,void *p,void *parent)
{Fixture *f=v;assert(p==&f->object && parent==&f->parent && f->started && f->owned_loop && f->added);f->started=0;}
static void clear(void *v,void *p)
{Fixture *f=v;assert(p==&f->object && !f->started && !f->added && f->installed);f->installed=0;f->owned_loop=0;}
static void release(void *v,void *p)
{Fixture *f=v;assert(p!=&f->parent && !f->added && !f->started);if(p==&f->object)assert(!f->attached && !f->installed);if(p==&f->loop)assert(!f->gate && !f->object);assert(*(int *)p);*(int *)p=0;f->released++;}
static AhvUsbLifecycleOps ops(Fixture *f)
{return (AhvUsbLifecycleOps){f,object,initialize,loop,install,gate,add,remove_event,attach,detach,start,stop,clear,release};}
int main(void)
{
    for(int fail=0;fail<=8;fail++) {
        Fixture f={.parent=1,.fail=fail};AhvUsbLifecycle s={0};AhvUsbLifecycleOps o=ops(&f);
        int rc=ahv_usb_lifecycle_prepare(&s,&o,&f.parent);
        if(fail)assert(rc==AHV_USB_IO && !ahv_usb_lifecycle_owned(&s));
        else {
            assert(!rc && s.started && s.added && s.attached);
            assert(ahv_usb_lifecycle_prepare(&s,&o,&f.parent)==AHV_USB_BUSY);
            f.remove_fail=1;assert(ahv_usb_lifecycle_dispose(&s)==AHV_USB_IO);
            assert(ahv_usb_lifecycle_owned(&s) && s.added && s.attached && s.object && s.gate && s.loop);
            assert(!s.started && s.cleanup_error==AHV_USB_IO && !f.released);
            f.remove_fail=0;assert(!ahv_usb_lifecycle_dispose(&s));
        }
        assert(!f.started && !f.attached && !f.added && !f.installed);
        assert(f.allocated==f.released && !f.object && !f.loop && !f.gate);
        assert(!ahv_usb_lifecycle_dispose(&s));
        assert(f.allocated==f.released);
        f.fail=0;f.step=0;assert(!ahv_usb_lifecycle_prepare(&s,&o,&f.parent));
        assert(!ahv_usb_lifecycle_dispose(&s) && f.allocated==f.released);
    }
    puts("SYNTHETIC_USB_LIFECYCLE_PASS");return 0;
}
