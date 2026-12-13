/* SPDX-License-Identifier: MIT
 * Original CPU diagnostic. Addresses belong ONLY to the QEMU virt test layout.
 */
#define REPORT_BASE 0x40300000
#define TABLE_BASE  0x40400000
#define DATA_BASE   0x40500000
#define DATA_ALIAS  0xc0500000
#define BAD_ADDRESS 0x60000000
#define UART_PHYS   0x09000000
#define UART_ALIAS  0xf0900000
/* Section, privileged RW, XN, shared Device (TEX=000 C=0 B=1). */
#define UART_DESCRIPTOR (UART_PHYS | 0x10416)
#define R_MAGIC 0
#define R_SVC 4
#define R_THUMB 8
#define R_UND_MODE 12
#define R_UND_SPSR 16
#define R_UDF_COUNT 20
#define R_PPMR_RESULT 24
#define R_PPMR_VALUE 28
#define R_MMU_SCTLR 32
#define R_ALIAS_VALUE 36
#define R_DFSR 40
#define R_DFAR 44
#define R_ABT_MODE 48
#define R_ABORT_COUNT 52
#define R_DONE 56
#define R_FAILURE 60
#define R_MIDR 64
#define R_INITIAL_SCTLR 68
#define R_FINAL_SVC 72
#define R_MMFR0 76
#define R_ABT_SPSR 80
#define R_EXIT_PC 84
#define R_UART_DESCRIPTOR 88
#define R_UART_DONE 92
#define REPORT_BYTES 96
#define REPORT_MAGIC 0x41333231
#define DATA_PATTERN 0x13579bdf
