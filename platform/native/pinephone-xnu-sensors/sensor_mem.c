/* SPDX-License-Identifier: MIT */
#include <stddef.h>
/* Original freestanding byte copies for compiler-generated structure copies.
 * The private builder uses -fno-builtin to prevent recursive lowering. */
void *memcpy(void *out,const void *in,size_t n)
{
    unsigned char *d=out;const unsigned char *s=in;
    for(size_t i=0;i<n;++i)d[i]=s[i];
    return out;
}
void *memset(void *out,int value,size_t n)
{
    unsigned char *d=out;
    for(size_t i=0;i<n;++i)d[i]=(unsigned char)value;
    return out;
}
void __aeabi_memcpy(void *out,const void *in,size_t n) {(void)memcpy(out,in,n);}
void __aeabi_memcpy4(void *out,const void *in,size_t n) {(void)memcpy(out,in,n);}
void __aeabi_memcpy8(void *out,const void *in,size_t n) {(void)memcpy(out,in,n);}
void __aeabi_memclr(void *out,size_t n) {(void)memset(out,0,n);}
void __aeabi_memclr4(void *out,size_t n) {(void)memset(out,0,n);}
void __aeabi_memclr8(void *out,size_t n) {(void)memset(out,0,n);}
