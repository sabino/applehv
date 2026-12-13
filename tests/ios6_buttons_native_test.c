/* SPDX-License-Identifier: MIT
 * SYNTHETIC actual original frontend lifecycle fixture, no Apple implementation.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
extern int ios6_buttons_start(void *,void *);
uintptr_t xnu_buttons_vtable[239],xnu_buttons_names[8]={1,2};
static uint32_t bridge[2];
static uintptr_t object[0x12c/4];
typedef struct {void *owner;void (*action)(void *,void *);unsigned enabled,attached,delay,released;} Timer;
static Timer timers[2];
static unsigned made,gate,loop_released,updates,free_calls,stop_calls,destruct_calls;
static unsigned opens,closes,power_setup_calls,metadata;
static unsigned fail;
static int loop_token;
uintptr_t xnu_io_map(uintptr_t p,uintptr_t n)
{assert(p==0x0b000000 && n==8);return (uintptr_t)bridge;}
int xnu_hid_handle_start(void *o,void *p)
{assert(o==object && p);return fail!=1;}
void xnu_hid_stop(void *o,void *p){assert(o==object && p);++stop_calls;}
void xnu_buttons_original_free(void *o){assert(o==object);++free_calls;}
int xnu_hid_handle_open(void *o,void *c,uint32_t n,void *arg)
{assert(o==object && c && n==7 && arg);++opens;return 1;}
void xnu_hid_handle_close(void *o,void *c,uint32_t n)
{assert(o==object && c && n==7);++closes;}
void *xnu_workloop(void){return fail==2?0:&loop_token;}
void *xnu_timer(void *o,void (*fn)(void *,void *))
{assert(o==object && made<2);unsigned i=made++;if(fail==3+i)return 0;timers[i].owner=o;timers[i].action=fn;return &timers[i];}
int32_t xnu_add_source(void *l,void *t)
{assert(l==&loop_token);Timer *s=t;unsigned i=(unsigned)(s-timers);if(fail==5+i)return -1;s->attached=1;return 0;}
int32_t xnu_remove_source(void *l,void *t)
{assert(l==&loop_token && gate);Timer *s=t;assert(s->attached);s->attached=0;return 0;}
void xnu_close_gate(void *l){assert(l==&loop_token);++gate;}
void xnu_open_gate(void *l){assert(l==&loop_token && gate);--gate;}
int32_t xnu_timeout_us(void *t,uint32_t n)
{Timer *s=t;assert(s->enabled && s->attached && gate);s->delay=n;return 0;}
void xnu_cancel_timeout(void *t){Timer *s=t;s->delay=0;}
void xnu_timer_enable(void *t){Timer *s=t;assert(s->attached);s->enabled=1;}
void xnu_release(void *o)
{if(o==&loop_token){++loop_released;return;}Timer *s=o;assert(!s->attached && !s->delay);++s->released;}
void xnu_buttons_update(void *o,uint32_t n,uint32_t v)
{assert(o==object && gate && n<2 && v<=1);++updates;object[0xf8/4]=(object[0xf8/4]&~(1u<<n))|(v<<n);}
int xnu_set_bytes(void *o,const char *k,const void *p,uint32_t n)
{assert(o==object);if(!strcmp(k,"button-names")){assert(n==10 && !memcmp(p,"hold\0menu\0",10));metadata|=1;}
 else{assert(!strcmp(k,"AppleHVVirtualInputs") && n==19);metadata|=2;}return 1;}
void xnu_buttons_power_setup(void *o,void *p){assert(o==object && p);++power_setup_calls;}
void xnu_log(const char *fmt,...){(void)fmt;}
void xnu_panic(const char *fmt,...){(void)fmt;abort();}
static void dtor(void *o){assert(o==object);++destruct_calls;}
static void invoke(Timer *t){xnu_close_gate(&loop_token);t->action(t->owner,t);xnu_open_gate(&loop_token);}
static void reset(unsigned failure)
{memset(object,0,sizeof(object));object[0]=(uintptr_t)xnu_buttons_vtable;
 memset(timers,0,sizeof(timers));made=gate=loop_released=updates=metadata=0;fail=failure;bridge[0]=bridge[1]=0;}
int main(void)
{
 xnu_buttons_vtable[0]=(uintptr_t)dtor;xnu_buttons_vtable[1]=(uintptr_t)dtor;
 for(unsigned f=1;f<=6;++f){reset(f);assert(!ios6_buttons_start(object,&loop_token));assert(object[0]==(uintptr_t)xnu_buttons_vtable && !gate);
  for(unsigned i=0;i<made;++i)if(timers[i].owner)assert(timers[i].released==1 && !timers[i].attached);
  if(f>2)assert(loop_released==1);}
 reset(0);bridge[0]=1;bridge[1]=40;
 assert(ios6_buttons_start(object,&loop_token));assert(metadata==3 && object[0xfc/4]==2 && object[0x100/4]==1 && object[0x104/4]==2);
 assert(timers[0].delay==5000 && timers[1].delay==14000 && power_setup_calls==1);
 assert(!ios6_buttons_start(object,&loop_token));
 uintptr_t *table=(uintptr_t *)object[0];
 invoke(&timers[1]);assert(updates==2 && object[0xf8/4]==1);
 bridge[0]=3;++bridge[1];invoke(&timers[0]);assert(updates==2 && timers[1].delay==14000);
 invoke(&timers[1]);assert(updates==4 && object[0xf8/4]==3);
 bridge[0]=0;++bridge[1];invoke(&timers[0]);invoke(&timers[1]);assert(updates==6 && !object[0xf8/4]);
 uint32_t (*power)(void *,uint32_t,void *)=(void *)table[0x2f8/4];
 assert(power(object,2,&loop_token)==0xe00002bcu);
 assert(!power(object,0,&loop_token) && !timers[0].delay && !timers[1].delay);
 unsigned before=updates;invoke(&timers[0]);invoke(&timers[1]);assert(updates==before && !timers[0].delay && !timers[1].delay);
 assert(!power(object,1,&loop_token) && timers[0].delay==5000 && timers[1].delay==14000);
 int (*open)(void *,void *,uint32_t,void *)=(void *)table[0x174/4];
 void (*close)(void *,void *,uint32_t)=(void *)table[0x178/4];
 assert(open(object,&loop_token,7,&loop_token) && opens==1);close(object,&loop_token,7);assert(closes==1);
 void (*stop)(void *,void *)=(void *)table[0x164/4];stop(object,&loop_token);
 assert(stop_calls==1 && object[0]==(uintptr_t)xnu_buttons_vtable && !object[0x70/4] && !object[0xf4/4] && loop_released==1);
 assert(timers[0].released==1 && timers[1].released==1 && !gate);
 before=updates;timers[0].action(object,&timers[0]);timers[1].action(object,&timers[1]);assert(updates==before);
 ((void (*)(void *))table[0x34/4])(object);assert(free_calls==1);
 reset(0);assert(ios6_buttons_start(object,&loop_token));table=(uintptr_t *)object[0];
 ((void (*)(void *))table[0])(object);assert(destruct_calls==1 && object[0]==(uintptr_t)xnu_buttons_vtable && loop_released==1);
 puts("SYNTHETIC_IOS6_BUTTONS_NATIVE_LIFECYCLE_PASS");
}
