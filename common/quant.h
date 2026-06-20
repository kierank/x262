/*****************************************************************************
 * quant.h: quantization and level-run
 *****************************************************************************
 * Copyright (C) 2005-2025 x264 project
 *
 * Authors: Loren Merritt <lorenm@u.washington.edu>
 *          Fiona Glaser <fiona@x264.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02111, USA.
 *
 * This program is also available under a commercial proprietary license.
 * For more information, contact us at licensing@x264.com.
 *****************************************************************************/

#ifndef X264_QUANT_H
#define X264_QUANT_H

#if HAVE_MPEG2
/* Context for the MPEG-2 trellis DP function. One pointer arg keeps the
 * C-to-asm boundary cheap (no register/stack marshalling of 15+ operands);
 * the asm reads fields at fixed offsets, so field order is ABI: append only.
 * All tables are built by the caller (x264_quant_8x8_trellis_mpeg2); the
 * function runs the predecessor DP over the candidate list and the terminal
 * scan, writes back[]/lev[] (indexed by scan position), and returns the scan
 * position of the last kept coefficient (first-1 = none kept). */
typedef struct
{
    const uint16_t *n;             /* candidate magnitudes, flat-indexed */
    const int32_t *gain;           /* [2][64] flat-indexed candidate gains, see trellis_setup_mpeg2 */
    const uint8_t *scan;           /* scan position -> flat position */
    const uint8_t *list;           /* kept-candidate scan positions, ascending */
    int cnt;                       /* list entries; caller handles cnt <= 1 */
    int first;                     /* 1 intra (DC excluded), 0 inter */
    int inter;
    int64_t lambda;
    int64_t esc_lam;               /* escape-coded (run,level) rate * lambda */
    const int64_t (*rate_lam)[32]; /* per-level rate rows, run 0..31 */
    int max_lev;                   /* highest valid rate_lam row (<= 40) */
    const int64_t *esc_row;        /* all-esc_lam row; valid iff a level > max_lev occurs */
    int *back;                     /* out: predecessor scan pos per kept state */
    int *lev;                      /* out: chosen magnitude per kept state */
} x264_trellis_dp_ctx_t;

/* Whole-block MPEG-2 trellis (quantf.trellis_8x8_mpeg2): everything
 * x264_quant_8x8_trellis_mpeg2 does after the intra DC is quantized, through
 * the clip, the scan and the dequant. */
typedef struct
{
    const udctcoef *quant_mf;
    const udctcoef *quant_bias0;
    const int *dequant_mf;
    const uint8_t *scan;           /* scan position -> flat position */
    const uint8_t (*bits)[64];     /* VLC size incl. sign per [level][run]; row 0 and run >= 32 are escape (24) */
    int64_t lambda;
    int intra;
    int dc;                        /* intra: the already-quantized DC */
    dctcoef *level;                /* out: clipped levels in scan order, written iff nonzero */
    int dc_shift;                  /* intra: 3 - intra_dc_precision */
} x264_trellis_qctx_t;

/* MPEG-2 trellis writeback (quantf.trellis_finish_mpeg2) */
typedef struct
{
    const uint16_t *n;             /* candidate centre magnitude, flat */
    uint64_t kept;                 /* flat bit f: a level is coded at f */
    uint64_t nm1;                  /* flat bit f: it is n[f]-1, not n[f] */
    const int *dequant_mf;
    int intra;
    int dc;                        /* intra: the quantized DC */
    int dc_shift;                  /* intra: 3 - intra_dc_precision */
} x264_trellis_fctx_t;
#endif

typedef struct
{
    int (*quant_8x8)  ( dctcoef dct[64], udctcoef mf[64], udctcoef bias[64] );
    int (*quant_4x4)  ( dctcoef dct[16], udctcoef mf[16], udctcoef bias[16] );
    int (*quant_4x4x4)( dctcoef dct[4][16], udctcoef mf[16], udctcoef bias[16] );
    int (*quant_4x4_dc)( dctcoef dct[16], int mf, int bias );
    int (*quant_2x2_dc)( dctcoef dct[4], int mf, int bias );

    void (*dequant_8x8)( dctcoef dct[64], int dequant_mf[6][64], int i_qp );
    void (*dequant_4x4)( dctcoef dct[16], int dequant_mf[6][16], int i_qp );
    void (*dequant_4x4_dc)( dctcoef dct[16], int dequant_mf[6][16], int i_qp );

    void (*idct_dequant_2x4_dc)( dctcoef dct[8], dctcoef dct4x4[8][16], int dequant_mf[6][16], int i_qp );
    void (*idct_dequant_2x4_dconly)( dctcoef dct[8], int dequant_mf[6][16], int i_qp );

    int (*optimize_chroma_2x2_dc)( dctcoef dct[4], int dequant_mf );
    int (*optimize_chroma_2x4_dc)( dctcoef dct[8], int dequant_mf );

    void (*denoise_dct)( dctcoef *dct, uint32_t *sum, udctcoef *offset, int size );

    int (*decimate_score15)( dctcoef *dct );
    int (*decimate_score16)( dctcoef *dct );
    int (*decimate_score64)( dctcoef *dct );
    int (*coeff_last[14])( dctcoef *dct );
    int (*coeff_last4)( dctcoef *dct );
    int (*coeff_last8)( dctcoef *dct );
    int (*coeff_level_run[13])( dctcoef *dct, x264_run_level_t *runlevel );
    int (*coeff_level_run4)( dctcoef *dct, x264_run_level_t *runlevel );
    int (*coeff_level_run8)( dctcoef *dct, x264_run_level_t *runlevel );

#if HAVE_MPEG2
    void (*dequant_mpeg2_intra)( dctcoef dct[64], int dequant_mf[64], int precision );
    void (*dequant_mpeg2_inter)( dctcoef dct[64], int dequant_mf[64] );
    void (*coeff_clip_mpeg2)( dctcoef dct[64] );
    /* MPEG-2 trellis per-level rate row: dst[run] = bits[run]*lambda, run 0..31. */
    void (*trellis_rate_build_mpeg2)( int64_t *dst, const uint16_t *bits, int64_t lambda );
    /* MPEG-2 trellis per-position setup: fills n[0..63] and returns nonzero
     * iff any position quantizes to a nonzero magnitude, the intra DC (flat
     * position 0) excepted. gain[2][64] is filled only in that case; on a zero
     * return it is untouched. */
    int (*trellis_setup_mpeg2)( uint16_t *n, int32_t *gain, const dctcoef *dct,
                                const udctcoef *quant_mf, const udctcoef *quant_bias0,
                                const int *dequant_mf, int intra );
    /* MPEG-2 trellis DP over the candidate list (see x264_trellis_dp_ctx_t). */
    int (*trellis_dp_mpeg2)( const x264_trellis_dp_ctx_t *t );
    /* For short lists; rates and lambda scaled by 256. NULL: always trellis_dp_mpeg2. */
    int (*trellis_dp_small_mpeg2)( const x264_trellis_dp_ctx_t *t );
    /* MPEG-2 trellis: scan-order list of the positions s (0..63) with
     * n[scan[s]] != 0; returns the count. Entries past the count are
     * undefined. */
    int (*trellis_list_mpeg2)( uint8_t *list, const uint16_t *n, const uint8_t *scan );
    /* Whole-block MPEG-2 trellis, as x264_quant_8x8_trellis_mpeg2: returns
     * nonzero iff any level (the intra DC included) is nonzero, and then
     * leaves the clipped levels in scan order in q->level and the dequantized
     * block, mismatch control included, in dct. Otherwise dct is zeroed and
     * q->level untouched. NULL selects the C path in
     * x264_quant_8x8_trellis_mpeg2, which is the reference. */
    int (*trellis_8x8_mpeg2)( dctcoef dct[64], const x264_trellis_qctx_t *q );
    /* The levels of f->kept, signed as dct, clipped to the 12-bit escape range
     * and with the intra DC in: if any is nonzero, writes them to flat (raster
     * order), dequantizes them into dct with mismatch control and returns 1;
     * otherwise zeroes dct and returns 0 (flat is then undefined). */
    int (*trellis_finish_mpeg2)( dctcoef dct[64], dctcoef flat[64], const x264_trellis_fctx_t *f );
    /* Two blocks with the same scan, VLC table, lambda and intra flag, each as
     * trellis_8x8_mpeg2; returns nz0 | nz1<<1. NULL makes
     * x264_quant_8x8_trellis_mpeg2_x2 call the single path twice. */
    int (*trellis_8x8_mpeg2_x2)( dctcoef *dct0, dctcoef *dct1,
                                 const x264_trellis_qctx_t *q0, const x264_trellis_qctx_t *q1 );
#endif

#define TRELLIS_PARAMS const int *unquant_mf, const uint8_t *zigzag, int lambda2,\
                       int last_nnz, dctcoef *coefs, dctcoef *quant_coefs, dctcoef *dct,\
                       uint8_t *cabac_state_sig, uint8_t *cabac_state_last,\
                       uint64_t level_state0, uint16_t level_state1
    int (*trellis_cabac_4x4)( TRELLIS_PARAMS, int b_ac );
    int (*trellis_cabac_8x8)( TRELLIS_PARAMS, int b_interlaced );
    int (*trellis_cabac_4x4_psy)( TRELLIS_PARAMS, int b_ac, dctcoef *fenc_dct, int psy_trellis );
    int (*trellis_cabac_8x8_psy)( TRELLIS_PARAMS, int b_interlaced, dctcoef *fenc_dct, int psy_trellis );
    int (*trellis_cabac_dc)( TRELLIS_PARAMS, int num_coefs );
    int (*trellis_cabac_chroma_422_dc)( TRELLIS_PARAMS );
} x264_quant_function_t;

#define x264_quant_init x264_template(quant_init)
void x264_quant_init( x264_t *h, uint32_t cpu, x264_quant_function_t *pf );

#endif
