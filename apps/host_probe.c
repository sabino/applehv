/* SPDX-License-Identifier: MIT
 * Read-only capability report. Never creates a VM or attempts to elevate access.
 */
#include <stdbool.h>
#include <stdio.h>
#if defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/kvm.h>
#endif
int main(void) {
    bool opened=false;int api=-1,el1=-1;
#if defined(__aarch64__)
    const char *arch="aarch64";
#elif defined(__x86_64__)
    const char *arch="x86_64";
#else
    const char *arch="other";
#endif
#if defined(__linux__)
    int fd=open("/dev/kvm",O_RDONLY);
    if(fd>=0) {
        opened=true;api=ioctl(fd,KVM_GET_API_VERSION,0);
#if defined(__aarch64__) && defined(KVM_CAP_ARM_EL1_32BIT)
        el1=ioctl(fd,KVM_CHECK_EXTENSION,KVM_CAP_ARM_EL1_32BIT);
#endif
        close(fd);
    }
#endif
    printf("{\"schema_version\":1,\"architecture\":\"%s\",\"kvm_opened\":%s,"
           "\"kvm_api_version\":%d,\"arm_el1_32bit_capability\":%d,"
           "\"arm1176_compatibility\":\"not_tested\",\"ios_boot_tested\":false}\n",
           arch,opened?"true":"false",api,el1);
    return 0;
}
