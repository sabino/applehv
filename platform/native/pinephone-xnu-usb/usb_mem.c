/* SPDX-License-Identifier: MIT */
#include <stddef.h>
#include <stdint.h>
void *memcpy(void *out,const void *in,size_t n)
{unsigned char *d=out;const unsigned char *s=in;while(n--)*d++=*s++;return out;}
void *memset(void *out,int value,size_t n)
{unsigned char *d=out;while(n--)*d++=(unsigned char)value;return out;}
void *memmove(void *out,const void *in,size_t n)
{
    unsigned char *d=out;const unsigned char *s=in;
    if((uintptr_t)d>(uintptr_t)s && (uintptr_t)d-(uintptr_t)s<n)
        while(n) {--n;d[n]=s[n];}
    else while(n--)*d++=*s++;
    return out;
}
void __aeabi_memcpy(void *out,const void *in,size_t n) {(void)memcpy(out,in,n);}
void __aeabi_memcpy4(void *out,const void *in,size_t n) {(void)memcpy(out,in,n);}
void __aeabi_memcpy8(void *out,const void *in,size_t n) {(void)memcpy(out,in,n);}
void __aeabi_memmove4(void *out,const void *in,size_t n) {(void)memmove(out,in,n);}
void __aeabi_memclr(void *out,size_t n) {(void)memset(out,0,n);}
void __aeabi_memclr4(void *out,size_t n) {(void)memset(out,0,n);}
void __aeabi_memclr8(void *out,size_t n) {(void)memset(out,0,n);}
