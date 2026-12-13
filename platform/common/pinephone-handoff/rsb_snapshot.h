/* SPDX-License-Identifier: MIT */
#ifndef AHV_RSB_SNAPSHOT_H
#define AHV_RSB_SNAPSHOT_H
#include <stdint.h>
typedef struct {
    void *context;
    uint32_t (*read)(void *, uintptr_t);
    void (*write)(void *, uintptr_t, uint32_t);
    uint64_t (*counter)(void *);
} AhvSnapshotIO;
typedef struct {
    AhvSnapshotIO io;
    uint32_t ctrl, addr, data, command, device;
    unsigned active;
} AhvSnapshotRSB;
/* Default reader uses an existing idle bus. The owner-approved explicit
 * native-init trial may select PMIC RSB mode and assign its runtime address;
 * it never writes a regulator, charger, clock gate/reset or pinmux. */
int ahv_snapshot_rsb_native_init(const AhvSnapshotIO *);
int ahv_snapshot_rsb_begin(AhvSnapshotRSB *, const AhvSnapshotIO *);
int ahv_snapshot_rsb_read(AhvSnapshotRSB *, uint8_t, uint8_t *);
int ahv_snapshot_rsb_end(AhvSnapshotRSB *);
#endif
