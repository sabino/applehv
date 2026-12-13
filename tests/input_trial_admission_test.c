/* SPDX-License-Identifier: MIT */
/* Synthetic queue/worker model. Never firmware or physical execution. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define AHV_INPUT_TRIAL_HOST_TEST 1
#include "../platform/native/pinephone-xnu-input/trial_admission.c"
static uint32_t psr=0x13,cpu;
static unsigned depth,retains,word_reads,queue_member,cancel_result=99;
static int interrupt_context,bad_guard=-1,bad_word,close_during_retain,late_during_cancel;
#define SELF ((void *)(uintptr_t)0xc1001000u)
#define CALL ((void *)(uintptr_t)0xc1002000u)
#define CALLBACK 0xc0832000u
uint32_t ahv_input_trial_test_psr(void){return psr;}
uint32_t ahv_input_trial_test_cpu(void){return cpu;}
uint32_t ahv_input_trial_test_enter(void)
{assert(!depth);++depth;uint32_t t=psr;psr|=0x80;return t;}
void ahv_input_trial_test_leave(uint32_t t)
{assert(depth==1);--depth;psr=t;}
uint32_t ahv_input_trial_test_crc(uint32_t a,uint32_t n)
{
    assert(!depth);
    for(unsigned i=0;i<sizeof(guards)/sizeof(guards[0]);++i)
        if(guards[i].address==a && guards[i].bytes==n)return guards[i].crc^(bad_guard==(int)i);
    assert(0);return 0;
}
uintptr_t ahv_input_trial_test_word(void *p,uint32_t off)
{
    assert(!depth);++word_reads;
    if(p==(void *)(uintptr_t)BUTTON_TABLE) {
        if(off==0x10)return RETAIN^(bad_word==1);
        if(off==0x24)return TAGGED_RETAIN^(bad_word==2);
    } else if(p==SELF && off==0) {
        assert(r.active);return BUTTON_TABLE^(bad_word==3);
    } else if(p==CALL) {
        assert(r.active && r.ready_busy);
        if(off==8)return bad_word==4;
        if(off==0xc)return CALLBACK^(bad_word==5);
        if(off==0x10)return bad_word==6;
    }
    assert(0);return 0;
}
int ahv_input_trial_test_interrupt(void){assert(!depth);return interrupt_context;}
void ahv_input_trial_test_retain(void *p)
{
    assert(p==SELF && !depth && !(psr&0x80) && r.active && r.ready_busy);++retains;
    if(close_during_retain)assert(ahv_input_trial_close()==AHV_INPUT_TRIAL_BUSY);
}
int ahv_input_trial_test_cancel(void *p)
{
    assert(p==CALL && !depth && !(psr&0x80) && !r.active && r.closing);
    if(late_during_cancel)assert(ahv_input_trial_callback_enter()==AHV_INPUT_TRIAL_CLOSED);
    unsigned old=queue_member;queue_member=0;return cancel_result==99?(int)old:(int)cancel_result;
}
static void initialize(void)
{
    assert(!ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF));
    assert(!ahv_input_trial_call_owned(CALL,CALLBACK));
    assert(!ahv_input_trial_may_rearm());queue_member=1;
    assert(!ahv_input_trial_ready_leave());assert(retains==1 && !r.active);
}
int main(int argc,char **argv)
{
    assert(argc==2);const char *s=argv[1];
    if(!strncmp(s,"guard-",6)) {
        bad_guard=s[6]-'0';assert(bad_guard>=0 && bad_guard<6);
        assert(ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF)==AHV_INPUT_TRIAL_GUARD);
        assert(!retains && !r.active && r.closing);
    } else if(!strncmp(s,"word-",5)) {
        bad_word=s[5]-'0';assert(bad_word>=1 && bad_word<=6);
        int rc=ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF);
        if(bad_word<=3){assert(rc==AHV_INPUT_TRIAL_GUARD && !retains && !r.active);}
        else {assert(!rc && retains==1);
            assert(ahv_input_trial_call_owned(CALL,CALLBACK)==AHV_INPUT_TRIAL_GUARD);
            assert(!ahv_input_trial_ready_leave());assert(!r.owned_call);}
        assert(r.closing);
    } else if(!strcmp(s,"identity")) {
        assert(ahv_input_trial_ready_enter("4A102",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF)==AHV_INPUT_TRIAL_ARGUMENT);
        assert(!word_reads && !retains);
    } else if(!strcmp(s,"hash")) {
        assert(ahv_input_trial_ready_enter("7E18","wrong",SELF)==AHV_INPUT_TRIAL_ARGUMENT);
        assert(!word_reads && !retains);
    } else if(!strcmp(s,"irq") || !strcmp(s,"mode") || !strcmp(s,"cpu") || !strcmp(s,"interrupt")) {
        if(!strcmp(s,"irq"))psr=0x93;
        if(!strcmp(s,"mode"))psr=0x12;
        if(!strcmp(s,"cpu"))cpu=1;
        if(!strcmp(s,"interrupt"))interrupt_context=1;
        uint32_t before=psr;
        assert(ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF)==AHV_INPUT_TRIAL_CONTEXT);
        assert(psr==before && !retains && !r.active);
    } else if(!strcmp(s,"null-service")) {
        assert(ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,0)==AHV_INPUT_TRIAL_GUARD);
        assert(!retains && !r.active && r.closing);
    } else if(!strcmp(s,"ready-race")) {
        close_during_retain=1;
        assert(!ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF));
        assert(!ahv_input_trial_call_owned(CALL,CALLBACK));
        assert(ahv_input_trial_may_rearm()==AHV_INPUT_TRIAL_CLOSED);
        assert(!ahv_input_trial_ready_leave());assert(!ahv_input_trial_close());
        assert(retains==1 && r.retained_service && r.owned_call);
    } else {
        initialize();
        if(!strcmp(s,"late-worker")) {
            queue_member=0; /* Already dequeued; saved callback has not entered. */
            late_during_cancel=1;assert(!ahv_input_trial_close());
            unsigned reads=word_reads;
            assert(ahv_input_trial_callback_enter()==AHV_INPUT_TRIAL_CLOSED);
            assert(word_reads==reads && !r.active && !r.last_cancel_membership && retains==1);
            assert(!ahv_input_trial_cleanup_record(0,0));assert(!ahv_input_trial_halt_ready());
        } else if(!strcmp(s,"in-flight") || !strcmp(s,"self-stop") || !strcmp(s,"rearm-race")) {
            queue_member=0;assert(!ahv_input_trial_callback_enter());
            if(!strcmp(s,"rearm-race"))assert(!ahv_input_trial_may_rearm());
            assert(ahv_input_trial_close()==AHV_INPUT_TRIAL_BUSY);assert(!r.quiescent && !r.cancels);
            if(!strcmp(s,"rearm-race"))queue_member=1; /* Approved before close; queue call completes afterwards. */
            else assert(ahv_input_trial_may_rearm()==AHV_INPUT_TRIAL_CLOSED);
            assert(ahv_input_trial_cleanup_record(0,0)==AHV_INPUT_TRIAL_BUSY);
            assert(!ahv_input_trial_leave());assert(!ahv_input_trial_close());assert(!queue_member);
            assert(!ahv_input_trial_cleanup_record(0,0));assert(!ahv_input_trial_halt_ready());
        } else if(!strcmp(s,"ready-overlap")) {
            assert(!ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF));
            assert(!ahv_input_trial_callback_enter());assert(!ahv_input_trial_leave());
            assert(r.active==1 && r.ready_busy);
            assert(ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF)==AHV_INPUT_TRIAL_BUSY);
            assert(!ahv_input_trial_ready_leave());assert(retains==1 && !r.active);
        } else if(!strcmp(s,"repeat-ready")) {
            assert(!ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF));
            assert(!ahv_input_trial_ready_leave());assert(retains==1);
        } else if(!strcmp(s,"overflow-active") || !strcmp(s,"overflow-admitted")) {
            if(!strcmp(s,"overflow-active"))r.active=UINT32_MAX;else r.admitted=UINT32_MAX;
            assert(ahv_input_trial_callback_enter()==AHV_INPUT_TRIAL_STATE);
            assert(r.closing && r.admission_error==AHV_INPUT_TRIAL_STATE);
        } else if(!strcmp(s,"underflow")) {
            assert(ahv_input_trial_leave()==AHV_INPUT_TRIAL_STATE);assert(!r.active && r.closing);
        } else if(!strcmp(s,"wrong-leave")) {
            assert(!ahv_input_trial_ready_enter("7E18",AHV_INPUT_TRIAL_ORIGINAL_SHA256,SELF));
            assert(ahv_input_trial_leave()==AHV_INPUT_TRIAL_STATE);assert(r.active==1 && r.ready_busy);
        } else if(!strcmp(s,"cleanup-failure") || !strcmp(s,"unclean-report")) {
            assert(!ahv_input_trial_close());
            int first=!strcmp(s,"cleanup-failure")?-55:0;
            int status=!strcmp(s,"unclean-report")?-66:0;
            assert(ahv_input_trial_cleanup_record(first,status)==(first?first:status));
            assert(ahv_input_trial_halt_ready()==AHV_INPUT_TRIAL_BUSY);
            assert(r.retained_service && r.owned_call && retains==1);
            assert(!ahv_input_trial_cleanup_record(0,0));assert(!ahv_input_trial_halt_ready());
        } else if(!strcmp(s,"operation-error") || !strcmp(s,"poll-retry")) {
            assert(!ahv_input_trial_callback_enter());
            if(!strcmp(s,"poll-retry")) {
                ahv_input_trial_poll_result(-3);assert(!r.closing);
                ahv_input_trial_poll_result(-22);assert(!r.closing);
                ahv_input_trial_poll_result(0);assert(!r.closing);
            } else {ahv_input_trial_poll_result(-77);assert(r.closing && r.operation_error==-77);}
            assert(!ahv_input_trial_leave());assert(!ahv_input_trial_close());
            assert(!ahv_input_trial_cleanup_record(0,0));assert(!ahv_input_trial_halt_ready());
            if(!strcmp(s,"operation-error"))assert(r.operation_error==-77);
        } else if(!strcmp(s,"masked-report")) {
            psr=0x93;AhvInputTrialReport out;
            assert(!ahv_input_trial_report(&out));assert(psr==0x93 && out.retained_service && out.owned_call);
            assert(ahv_input_trial_callback_enter()==AHV_INPUT_TRIAL_CONTEXT);assert(psr==0x93 && !r.active);
        } else if(!strcmp(s,"bad-cancel")) {
            cancel_result=2;assert(ahv_input_trial_close()==AHV_INPUT_TRIAL_STATE);
            assert(!r.quiescent && r.owned_call && r.retained_service);
        } else if(!strcmp(s,"no-cleanup")) {
            assert(!ahv_input_trial_close());assert(ahv_input_trial_halt_ready()==AHV_INPUT_TRIAL_BUSY);
        } else assert(0);
    }
    assert(!depth);puts("SYNTHETIC_INPUT_TRIAL_ADMISSION_PASS");return 0;
}
