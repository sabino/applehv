/* SPDX-License-Identifier: MIT */
#include "lifecycle.h"
int ahv_usb_lifecycle_owned(const AhvUsbLifecycle *s)
{ return s && (s->object || s->loop || s->gate || s->added || s->attached || s->started); }
int ahv_usb_lifecycle_dispose(AhvUsbLifecycle *s)
{
    if(!s || !s->ops.release)return AHV_USB_ARGUMENT;
    /* No family clients or timer are permitted at this unpublished gate. */
    if(s->started) {s->ops.stop(s->ops.context,s->object,s->parent);s->started=0;}
    if(s->added) {
        int rc=s->ops.remove(s->ops.context,s->loop,s->gate);
        if(rc) {s->cleanup_error=rc;return rc;}
        s->added=0;
    }
    if(s->installed) {s->ops.clear(s->ops.context,s->object);s->installed=0;}
    if(s->gate) {s->ops.release(s->ops.context,s->gate);s->gate=0;}
    if(s->attached) {s->ops.detach(s->ops.context,s->object,s->parent);s->attached=0;}
    if(s->object) {s->ops.release(s->ops.context,s->object);s->object=0;}
    if(s->loop) {s->ops.release(s->ops.context,s->loop);s->loop=0;}
    s->initialized=0;s->parent=0;s->cleanup_error=0;return 0;
}
int ahv_usb_lifecycle_prepare(AhvUsbLifecycle *s,const AhvUsbLifecycleOps *o,void *parent)
{
    if(!s || !o || !parent || !o->object || !o->initialize || !o->loop ||
       !o->install || !o->gate || !o->add || !o->remove || !o->attach ||
       !o->detach || !o->start || !o->stop || !o->clear || !o->release)
        return AHV_USB_ARGUMENT;
    if(ahv_usb_lifecycle_owned(s))return AHV_USB_BUSY;
    *s=(AhvUsbLifecycle){.ops=*o,.parent=parent};int rc=AHV_USB_IO;
    s->object=o->object(o->context);if(!s->object)goto failed;
    if(!o->initialize(o->context,s->object))goto failed;
    s->initialized=1;
    s->loop=o->loop(o->context);if(!s->loop)goto failed;
    if(!o->install(o->context,s->object,s->loop))goto failed;
    s->installed=1;
    s->gate=o->gate(o->context,s->object);if(!s->gate)goto failed;
    rc=o->add(o->context,s->loop,s->gate);if(rc)goto failed;
    s->added=1;
    if(!o->attach(o->context,s->object,parent)) {rc=AHV_USB_IO;goto failed;}
    s->attached=1;
    if(!o->start(o->context,s->object,parent)) {rc=AHV_USB_IO;goto failed;}
    s->started=1;return 0;
failed:
    (void)ahv_usb_lifecycle_dispose(s);
    return rc?rc:AHV_USB_IO;
}
