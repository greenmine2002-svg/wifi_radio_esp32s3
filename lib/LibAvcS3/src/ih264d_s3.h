#pragma once

/* LibAvcS3 extension to i4_degrade_type, for i4_degrade_pics == 4.
 * Keep motion compensation and block means, omit inter residual detail. */
#define IH264D_S3_INTER_DC 0x1

/* Output only the source rows sampled by the 320x180 double-line renderer.
 * Reference pictures inside the decoder are always full height. */
#define IH264D_S3_SPARSE_216 0x10

/* Reserved application tag for a non-displayed intermediate picture. */
#define IH264D_S3_HIDDEN_TS 0xfffffffeU
