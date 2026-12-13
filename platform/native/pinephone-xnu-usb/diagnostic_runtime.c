/* SPDX-License-Identifier: MIT */
/* Original freestanding AEABI support for this separately linked diagnostic.
 * Volatile byte stores prevent lowering this body into another runtime call. */
void __aeabi_memclr8(void *memory,unsigned bytes)
{
    volatile unsigned char *out=memory;
    for(unsigned i=0;i<bytes;++i)out[i]=0;
}
