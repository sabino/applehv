/* SPDX-License-Identifier: MIT */
#include "native_thread_capture.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static const char *scenario;
static int main_token,worker_token,process_token,foreign_token,task_token,map_token;
static int cc_main_token,cc_process_token,cc_task_token,cc_map_token;
static void *current=&main_token;
static void *active_process=&process_token;
static unsigned thread_refs,task_refs,map_refs,ref_ops,drop_ops,suspends,resumes,reads,states;
static unsigned refs[2][3],actor_reads[2],actor_versions[2]={1018,2019};
static int stopped;
static int selected(const char *name) {return !strcmp(scenario,name);}
static unsigned actor(void *p,void *a,void *b) {assert(p==a || p==b);return p==b;}
static unsigned thread_actor(void *p) {return actor(p,&main_token,&cc_main_token);}
static unsigned process_actor(void *p) {return actor(p,&process_token,&cc_process_token);}
static unsigned task_actor(void *p) {return actor(p,&task_token,&cc_task_token);}
static unsigned map_actor(void *p) {return actor(p,&map_token,&cc_map_token);}
int fake_safe(void) {return !selected("unsafe");}
void *fake_current(void) {return current;}
void *fake_process(void) {return active_process;}
unsigned fake_pid(void *p) {return p==&foreign_token?19:18+process_actor(p);}
unsigned fake_version(void *p) {unsigned a=process_actor(p);return selected("process-version")?1019:actor_versions[a];}
unsigned fake_exiting(void *p) {(void)process_actor(p);return selected("exiting");}
const char *fake_name(void *p) {return process_actor(p)?(selected("cc-name")?"CommCenterx":"CommCenter"):(selected("name")?"lockdowndx":"lockdownd");}
void fake_reference(void *t) {unsigned a=thread_actor(t);++refs[a][0];++thread_refs;++ref_ops;}
void fake_deallocate(void *t) {unsigned a=thread_actor(t);assert(refs[a][0]==1 && !refs[a][1] && !refs[a][2] && !stopped);--refs[a][0];--thread_refs;++drop_ops;}
void *fake_task(void *t) {return selected("no-task")?0:(thread_actor(t)?&cc_task_token:&task_token);}
void fake_task_ref(void *t) {unsigned a=task_actor(t);assert(refs[a][0]==1);++refs[a][1];++task_refs;++ref_ops;}
void fake_task_drop(void *t) {unsigned a=task_actor(t);assert(refs[a][0]==1 && refs[a][1]==1 && !refs[a][2] && !stopped);--refs[a][1];--task_refs;++drop_ops;}
void *fake_map(void *t) {unsigned a=task_actor(t);assert(refs[a][1]);return selected("no-map")?0:(a?&cc_map_token:&map_token);}
void *fake_task_process(void *t) {unsigned a=task_actor(t);assert(refs[a][1]);return selected("task-process")?&foreign_token:(a?&cc_process_token:&process_token);}
void fake_map_ref(void *m) {unsigned a=map_actor(m);assert(refs[a][1]==1);++refs[a][2];++map_refs;++ref_ops;}
void fake_map_drop(void *m) {unsigned a=map_actor(m);assert(refs[a][2]==1 && refs[a][1]==1 && !stopped);--refs[a][2];--map_refs;++drop_ops;}
int fake_suspend(void *t)
{
    unsigned a=thread_actor(t);assert(refs[a][0] && refs[a][1] && refs[a][2] && !stopped);++suspends;
    if(selected("suspend-error"))return 37;
    stopped=(int)a+1;return 0;
}
int fake_state(void *t,int flavor,uint32_t *out,uint32_t *count)
{
    assert(stopped==(int)thread_actor(t)+1 && flavor==1 && *count==17);++states;
    if(selected("state-error"))return 14;
    for(unsigned i=0;i<17;++i)out[i]=0x1000+i;
    out[7]=0x30001000;out[13]=0x30000f00;out[14]=0x0000b449;out[15]=0x33aaf02c;out[16]=0x60000010;
    if(selected("bad-mode"))out[16]=0x60000013;
    if(selected("bad-endian"))out[16]|=0x200;
    if(selected("bad-pc"))out[15]=0xc0000000;
    if(selected("bad-sp"))out[13]=0x30001002;
    if(selected("bad-fp"))out[7]=0xfffffffcu;
    if(selected("short-state"))*count=16;
    return 0;
}
int fake_resume(void *t)
{unsigned a=thread_actor(t);assert(stopped==(int)a+1);++resumes;stopped=0;return selected("resume-error") || selected("usb-resume-error") || (selected("dual-resume-error") && a)?37:0;}
int fake_read(void *m,uint32_t address,void *output,uint32_t bytes)
{
    unsigned a=map_actor(m);assert(stopped==(int)a+1 && refs[a][2] && address>=0x30001000 && bytes==8);
    ++reads;++actor_reads[a];assert(actor_reads[a]<=8);
    if(selected("nested")) {
        AhvPeriodicThread other={.pid=18,.version=1018};
        ahv_thread_sample(&process_token,&other);assert(other.result==-2 && !other.available);
        assert(ahv_thread_capture_release()==-2);
    }
    if(selected("dual-nested")) {
        AhvPeriodicThread other={.pid=19,.version=2019};
        ahv_commcenter_thread_sample(&cc_process_token,&other);assert(other.result==-2 && !other.available);
        assert(ahv_thread_capture_release()==-2 && thread_refs==2 && task_refs==2 && map_refs==2);
    }
    if(selected("read-error"))return 1;
    uint32_t *pair=output;pair[0]=address+16;pair[1]=0x0000b449+2*reads;
    if(!selected("cap") && actor_reads[a]==3)pair[0]=0;
    if(selected("reverse"))pair[0]=address-16;
    if(selected("outside"))pair[0]=0xc0000000;
    if(selected("bad-return"))pair[1]=0xffffffff;
    return 0;
}
static void dual(void)
{
    AhvProcessObserverQuery q={.pid=18,.version=1018,.reason=AHV_QUERY_OTHER_CALLER,.caller_pc=0xb448};
    if(selected("cc-release-before"))assert(!ahv_thread_capture_release());
    if(!selected("cc-only") && !selected("cc-release-before"))ahv_thread_capture_main(&q,&main_token);
    if(selected("dual-conflict")) {
        ahv_thread_capture_commcenter(&process_token,&main_token,18,1018);
        assert(ref_ops==3);
    }
    current=&cc_main_token;active_process=&cc_process_token;
    uint32_t pid=selected("cc-pid")?18:19,version=selected("cc-version")?2018:2019;
    void *process=selected("cc-process")?&process_token:&cc_process_token;
    void *thread=selected("cc-current")?&main_token:&cc_main_token;
    ahv_thread_capture_commcenter(process,thread,pid,version);
    unsigned acquired=ref_ops;
    ahv_thread_capture_commcenter(process,thread,pid,version);assert(ref_ops==acquired);
    if(selected("cc-restart")) {
        actor_versions[1]=2020;
        ahv_thread_capture_commcenter(&cc_process_token,&cc_main_token,19,2020);assert(ref_ops==acquired);
    }
    current=&worker_token;
    AhvPeriodicThread lock={.pid=18,.version=1018},cc={.pid=19,.version=2019};
    ahv_thread_sample(&process_token,&lock);ahv_commcenter_thread_sample(&cc_process_token,&cc);
    assert(!stopped);
    int refused=selected("cc-name") || selected("cc-pid") || selected("cc-version") ||
        selected("cc-process") || selected("cc-current") || selected("cc-restart") || selected("cc-release-before");
    if(refused)assert(!cc.available && cc.result==-1);
    else if(selected("dual-resume-error"))assert(!cc.available && cc.result==37 && (cc.flags&AHV_THREAD_RESUME_FAILED));
    else assert(cc.available && cc.result==0 && cc.frame_count==3 && (cc.flags&AHV_THREAD_RESUMED));
    if(selected("cc-only") || selected("cc-release-before"))assert(!lock.available && lock.result==-1);
    else assert(lock.available && lock.result==0);
    /* Rows for the other held generation/process must never borrow its state. */
    AhvPeriodicThread wrong={.pid=19,.version=2019};
    ahv_thread_sample(&cc_process_token,&wrong);assert(!wrong.available && wrong.result==-1);
    wrong.pid=18;wrong.version=1018;ahv_commcenter_thread_sample(&process_token,&wrong);
    assert(!wrong.available && wrong.result==-1);
    assert(!ahv_thread_capture_release() && !thread_refs && !task_refs && !map_refs && ref_ops==drop_ops);
    assert(!ahv_thread_capture_release());
    current=&cc_main_token;ahv_thread_capture_commcenter(&cc_process_token,&cc_main_token,19,actor_versions[1]);
    assert(ref_ops==acquired && !thread_refs);
}
int main(int argc,char **argv)
{
    assert(argc==2);scenario=argv[1];
    if(!strncmp(scenario,"dual-",5) || !strncmp(scenario,"cc-",3)) {
        dual();puts("SYNTHETIC_NATIVE_MAIN_THREAD_PASS");return 0;
    }
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    if(selected("usb-normal") || selected("usb-resume-error") || selected("usb-released")) {
        if(selected("usb-released"))assert(!ahv_thread_capture_release());
        ahv_thread_capture_usb(&process_token,&main_token,18,1018);
        current=&worker_token;AhvPeriodicThread row={.pid=18,.version=1018};
        ahv_usb_thread_sample(&process_token,&row);
        if(selected("usb-released"))assert(!row.available && !thread_refs);
        else if(selected("usb-resume-error"))assert(!row.available && row.result==37 && resumes==1 && !stopped);
        else assert(row.available && resumes==1 && row.frame_count==3);
        assert(!ahv_thread_capture_release() && !thread_refs && !task_refs && !map_refs);
        puts("SYNTHETIC_NATIVE_MAIN_THREAD_PASS");return 0;
    }
#endif
    AhvProcessObserverQuery q={.pid=18,.version=1018,.reason=AHV_QUERY_OTHER_CALLER,.caller_pc=0xb448};
    if(selected("caller"))q.caller_pc=0xb449;
    if(selected("reason"))q.reason=AHV_QUERY_ACTIVATION;
    if(selected("copy-error"))q.copyin_error=14;
    if(selected("pid"))q.pid=19;
    if(selected("query-version"))q.version=1019;
    if(selected("release-before"))assert(!ahv_thread_capture_release());
    if(selected("wrong-current"))current=&worker_token;
    ahv_thread_capture_main(&q,&main_token);
    if(selected("no-task"))assert(ref_ops==1 && drop_ops==1);
    if(selected("no-map"))assert(ref_ops==2 && drop_ops==2);
    unsigned initial=ref_ops;
    ahv_thread_capture_main(&q,&main_token);assert(ref_ops==initial || selected("no-task") || selected("no-map"));
    current=&worker_token;
    AhvPeriodicThread row={.pid=18,.version=1018};
    if(selected("row-version"))row.version=1019;
    if(selected("self-sample"))current=&main_token;
    ahv_thread_sample(&process_token,&row);
    assert(!stopped);
    if(suspends) {
        if(selected("suspend-error"))assert(!resumes && row.result==37 && !row.available);
        else {
            assert(resumes==1 && states==1 && (row.flags&AHV_THREAD_SUSPENDED));
            if(selected("state-error"))assert(row.result==14 && !row.available && !reads);
            else if(selected("short-state") || selected("bad-mode") || selected("bad-endian") || selected("bad-pc"))
                assert(row.result==22 && !row.available && !reads);
            else if(selected("resume-error"))assert(row.result==37 && !row.available && (row.flags&AHV_THREAD_RESUME_FAILED));
            else {
                assert(row.result==0 && row.available && (row.flags&AHV_THREAD_RESUMED));
                if(selected("read-error"))assert(row.read_result==1 && !row.frame_count);
                if(selected("normal"))assert(row.frame_count==3 && row.read_result==0 && !(row.flags&AHV_THREAD_FRAME_PARTIAL));
                if(selected("cap"))assert(row.frame_count==8 && (row.flags&AHV_THREAD_FRAME_CAP));
                if(selected("reverse") || selected("outside") || selected("bad-return") || selected("bad-sp") || selected("bad-fp"))
                    assert(row.flags&AHV_THREAD_FRAME_PARTIAL);
            }
        }
    } else assert(row.result==-1 && !row.available);
    assert(!ahv_thread_capture_release() && !thread_refs && !task_refs && !map_refs);
    unsigned dropped=drop_ops;assert(!ahv_thread_capture_release() && drop_ops==dropped);
    current=&main_token;ahv_thread_capture_main(&q,&main_token);assert(!thread_refs && !task_refs && !map_refs);
    puts("SYNTHETIC_NATIVE_MAIN_THREAD_PASS");return 0;
}
