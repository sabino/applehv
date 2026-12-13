/* SPDX-License-Identifier: MIT */
/* Original read-only A64 peripheral preflight. Numeric hardware provenance:
 * pinned Linux v6.12 A64 DT, A64 CCU and sunxi MUSB register definitions.
 * No Linux implementation is copied here. */
#include "native_probe.h"
#include "transfers.h"

static uintptr_t page(AhvUsbPrint log,AhvUsbMapIO map,AhvUsbMapDevice device,
                      uint32_t physical)
{
    uintptr_t va=map(physical,4096),end=0;
    if(va)end=device(va,physical,physical+4096u,3);
    log("AHV_MUSB_MAP pa=%08x va=%08x end=%08x expected=%08x\n",
        physical,(uint32_t)va,(uint32_t)end,(uint32_t)(va?va+4096:0));
    return va && end==va+4096?va:0;
}
int ahv_usb_musb_observe(AhvUsbPrint log,AhvUsbMapIO map,AhvUsbMapDevice device)
{
    if(!log || !map || !device)return AHV_USB_ARGUMENT;
#ifndef AHV_MUSB_OBSERVE_HOST_TEST
    uint32_t psr;__asm__ volatile("mrs %0,cpsr" : "=r"(psr));
    if(psr&0x80u)return AHV_USB_NOT_READY;
#endif
    uintptr_t ccu=page(log,map,device,0x01c20000u);
    if(!ccu)return AHV_USB_NOT_READY;
    uint32_t bus=*(volatile uint32_t *)(ccu+0x60),
             reset=*(volatile uint32_t *)(ccu+0x2c0),
             phy=*(volatile uint32_t *)(ccu+0xcc);
    log("AHV_MUSB_CLOCK bus=%08x reset=%08x phy=%08x clocks_modified=0\n",bus,reset,phy);
    /* Bus OTG gate/reset bit23; PHY0 gate bit8 and reset bit0. */
    if(!(bus&0x800000u) || !(reset&0x800000u) || (phy&0x101u)!=0x101u) {
        log("AHV_MUSB_OBSERVE gated_or_reset=1 controller_accessed=0\n");
        return AHV_USB_NOT_READY;
    }
    uintptr_t usb=page(log,map,device,0x01c19000u);
    if(!usb)return AHV_USB_NOT_READY;
    /* These sunxi latches are W1C, not read-to-clear. No FIFO/status indexed
     * access, unknown version/CONFIGDATA, SRAM identity or VBUS-drive write. */
    uint8_t power=*(volatile uint8_t *)(usb+0x40),
            devctl=*(volatile uint8_t *)(usb+0x41),
            index=*(volatile uint8_t *)(usb+0x42),
            intr=*(volatile uint8_t *)(usb+0x4c),
            enable=*(volatile uint8_t *)(usb+0x50);
    uint16_t tx=*(volatile uint16_t *)(usb+0x44),rx=*(volatile uint16_t *)(usb+0x46),
             txe=*(volatile uint16_t *)(usb+0x48),rxe=*(volatile uint16_t *)(usb+0x4a),
             frame=*(volatile uint16_t *)(usb+0x54);
    /* The PHY shares this mapped page, starting at physical 01c19400. */
    uint32_t iscr=*(volatile uint32_t *)(usb+0x400),
             control=*(volatile uint32_t *)(usb+0x410),
             route=*(volatile uint32_t *)(usb+0x420);
    log("AHV_MUSB_OBSERVE power=%02x devctl=%02x index=%u intr=%02x enable=%02x tx=%04x rx=%04x txe=%04x rxe=%04x frame=%04x iscr=%08x phyctl=%08x route=%08x writes=0 published=0\n",
        power,devctl,index,intr,enable,tx,rx,txe,rxe,frame,iscr,control,route);
    return 0;
}
