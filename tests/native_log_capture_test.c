/* SPDX-License-Identifier: MIT */
#include "native_log_capture.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *scenario;
static int held,lookups,put_calls,reads,sizes,context_calls,microtimes;
static int context_token,credential_token,process_token,vnode_token;
static uint64_t ticks=0x100000000ull;
static int selected(const char *name) {return !strcmp(scenario,name);}
int fake_safe_context(void) {return !selected("unsafe-context");}
void *fake_context(void) {++context_calls;return selected("null-context")?0:&context_token;}
void *fake_credential(void *c) {assert(c==&context_token);return selected("null-credential")?0:&credential_token;}
void *fake_process(void *c) {assert(c==&context_token);return selected("null-process")?0:&process_token;}
int fake_lookup(const char *path,int flags,void **out,void *c)
{
    assert(!strcmp(path,"/private/var/logs/lockdownd.log") && !flags &&
           c==&context_token && !held && !*out);++lookups;
    if(selected("lookup-error"))return 2;
    if(selected("lookup-null"))return 0;
    held=1;*out=&vnode_token;return 0;
}
int fake_vtype(void *v) {assert(v==&vnode_token && held);return selected("nonregular")?2:1;}
static int64_t before_size(void)
{
    if(selected("empty") || selected("zero-inconsistent"))return 0;
    if(selected("huge"))return 65537;
    if(selected("negative-size"))return -1;
    if(selected("tail") || selected("tail-error"))return 15634;
    if(selected("medium") || selected("growth") || selected("shrink"))return 6000;
    if(selected("exact"))return 4096;
    return 2744;
}
int64_t fake_size(void *v)
{
    assert(v==&vnode_token && held);++sizes;
    if(sizes==2 && selected("growth"))return 6010;
    if(sizes==2 && selected("shrink"))return 3000;
    if(sizes==2 && selected("after-huge"))return 65537;
    return before_size();
}
static uint8_t content(uint64_t offset) {return (uint8_t)((offset*17u+3u)&255u);}
int fake_read(void *v,void *out,int count,int64_t offset,void *cred,int32_t *resid,void *p)
{
    assert(v==&vnode_token && held && cred==&credential_token && p==&process_token);
    assert(count==4096 && offset>=0 && offset<=65536 && *resid==count);
    ++reads;assert(reads<=2);
    if(selected("recursive")) {assert(ahv_log_capture(3)==-2);assert(!ahv_log_report());}
    int64_t actual=before_size();
    if(selected("zero-inconsistent"))actual=20;
    if(selected("shrink"))actual=3000;
    int bytes=actual>offset?(int)(actual-offset):0;if(bytes>count)bytes=count;
    if(selected("read-error") || (selected("tail-error") && reads==2))bytes=17;
    for(int i=0;i<bytes;++i)((uint8_t *)out)[i]=content((uint64_t)offset+(uint32_t)i);
    *resid=count-bytes;
    if(selected("bad-resid-negative"))*resid=-1;
    if(selected("bad-resid-large"))*resid=count+1;
    return selected("read-error") || (selected("tail-error") && reads==2)?5:0;
}
int fake_put(void *v)
{assert(v==&vnode_token && held==1);held=0;++put_calls;return selected("put-error")?71:0;}
uint64_t fake_tick(void) {return ticks+=100;}
void fake_microtime(AhvLogTimeval *out)
{++microtimes;out->seconds=1791400000;out->microseconds=selected("bad-calendar")?1000000:12;}
static void logger(const char *format,...)
{
    assert(!held);va_list args;va_start(args,format);vprintf(format,args);va_end(args);
}
int main(int argc,char **argv)
{
    assert(argc==2);scenario=argv[1];assert(!ahv_log_report());
    ahv_log_dump(0);
    if(selected("early-dump"))ahv_log_dump(logger);
    uint32_t flags=selected("missing-recovery")?1u:(selected("missing-worker")?2u:3u);
    int rc=ahv_log_capture(flags);const AhvLogReport *r=ahv_log_report();
    assert(r && r->abi==1 && r->published && !held);
    assert(r->result==rc && ahv_log_capture(3)==-2);
    assert(r->caller_flags==flags && r->reference_acquired==(unsigned)put_calls);
    if(selected("missing-recovery") || selected("missing-worker") || selected("unsafe-context")) {
        assert(rc==22 && !context_calls && !lookups && !microtimes && !reads);
    } else {
        assert(context_calls==1 && microtimes==2);
        if(selected("null-context") || selected("null-credential") || selected("null-process"))
            assert(rc==22 && !lookups && !put_calls && !reads);
        else if(selected("lookup-error"))assert(rc==2 && lookups==1 && !put_calls && !reads);
        else if(selected("lookup-null"))assert(rc==22 && !put_calls && !reads);
        else {
            assert(lookups==1 && put_calls==1 && r->reference_acquired);
            if(selected("nonregular") || selected("huge") || selected("negative-size"))
                assert(rc==22 && !reads && !r->size_valid);
            else {
                assert(reads>=1 && sizes==2);
                if(selected("put-error"))assert(rc==71 && !r->reference_released && !r->sized_bytes_covered);
                else if(selected("read-error") || selected("tail-error"))assert(rc==5 && !r->sized_bytes_covered);
                else if(selected("bad-resid-negative") || selected("bad-resid-large"))
                    assert(rc==22 && !r->windows[0].bytes && !r->windows[0].residual_valid);
                else assert(rc==0 && r->reference_released);
                if(selected("tail"))assert(r->middle_omitted && reads==2 &&
                    r->windows[0].bytes==4096 && r->windows[1].bytes==4096 &&
                    r->windows[1].offset==11538 && !r->sized_bytes_covered);
                if(selected("medium"))assert(r->sized_bytes_covered &&
                    r->windows[1].offset==4096 && r->windows[1].bytes==1904);
                if(selected("growth") || selected("shrink"))assert(r->size_changed && !r->sized_bytes_covered);
                if(selected("empty"))assert(r->ubc_zero_ambiguous && r->empty_read_confirmed && r->sized_bytes_covered);
                if(selected("zero-inconsistent"))assert(r->ubc_zero_ambiguous && !r->empty_read_confirmed && !r->sized_bytes_covered);
                if(selected("after-huge"))assert(!r->size_valid && !r->sized_bytes_covered);
            }
        }
        assert(r->begin.before_tick>0x100000000ull && r->end.after_tick>r->begin.after_tick);
        assert(r->begin.valid==(unsigned)!selected("bad-calendar"));
    }
    for(unsigned w=0;w<2;++w)for(unsigned i=0;i<r->windows[w].bytes;++i)
        assert(r->windows[w].data[i]==content(r->windows[w].offset+i));
    ahv_log_dump(logger);puts("SYNTHETIC_NATIVE_LOG_CAPTURE_PASS");return 0;
}
