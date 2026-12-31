/* SPDX-License-Identifier: Apache-2.0
 * Variable-stride ESP32-S3 block kernels for LibAvc.
 * The unaligned load sequence follows hdhrgit/VideoJet vj_mc_pie.S (3cac92e).
 * Modified to take independent strides, use aligned loads where possible and
 * never read around the first or last row of an unpadded source rectangle. */
    .section .iram1.tvblocks,"ax"
    .align 4
    .global tv_copy_rows
    .type tv_copy_rows, @function
/* a2 source, a3 destination, a4 src pitch, a5 dst pitch, a6 rows, a7 width */
tv_copy_rows:
    entry a1, 32
    or a8, a2, a4
    bbci a7, 4, .Lsmall
    extui a8, a8, 0, 4
    bnez a8, .Lunal16
    loopnez a6, .Lend16
    ee.vld.128.ip q0, a2, 0
    ee.vst.128.ip q0, a3, 0
    add a2, a2, a4
    add a3, a3, a5
.Lend16:
    retw
.Lsmall:
    extui a8, a8, 0, 3
    bnez a8, .Lunal8
    loopnez a6, .Lend8
    ee.vld.l.64.ip q0, a2, 0
    ee.vst.l.64.ip q0, a3, 0
    add a2, a2, a4
    add a3, a3, a5
.Lend8:
    retw
.macro middle store, size
.Lunal\size:
    loopnez a6, .LendU\size
    mov a9, a2
    ee.ld.128.usar.ip q1, a9, 16
    ee.ld.128.usar.ip q2, a9, 16
    ee.src.q q0, q1, q2
    \store q0, a3, 0
    add a2, a2, a4
    add a3, a3, a5
.LendU\size:
    retw
.endm
    middle ee.vst.128.ip, 16
    middle ee.vst.l.64.ip, 8
    .size tv_copy_rows, . - tv_copy_rows

    .align 4
    .global tv_dc8
    .type tv_dc8, @function
/* a2 prediction, a3 output, a4 src stride, a5 dst stride,
 * a6 replicated signed bias, a7 replicated 0x80. */
tv_dc8:
    entry a1, 32
    ee.movi.32.q q4, a6, 0
    ee.movi.32.q q4, a6, 1
    ee.movi.32.q q5, a7, 0
    ee.movi.32.q q5, a7, 1
    movi a8, 8
    loopnez a8, .Ldone
    ee.vld.l.64.ip q0, a2, 0
    ee.xorq q1, q0, q5
    ee.vadds.s8 q2, q1, q4
    ee.xorq q3, q2, q5
    ee.vst.l.64.ip q3, a3, 0
    add a2, a2, a4
    add a3, a3, a5
.Ldone:
    retw
    .size tv_dc8, . - tv_dc8
