/* SPDX-License-Identifier: MIT */
.syntax unified
.thumb
.section .text.pmgr_entry, "ax"
.global ios6_pmgr_entry
.type ios6_pmgr_entry, %function
.thumb_func
ios6_pmgr_entry:
    b.w ios6_pmgr_start
