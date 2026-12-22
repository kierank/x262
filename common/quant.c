/*****************************************************************************
 * quant.c: quantization and level-run
 *****************************************************************************
 * Copyright (C) 2005-2025 x264 project
 *
 * Authors: Loren Merritt <lorenm@u.washington.edu>
 *          Fiona Glaser <fiona@x264.com>
 *          Christian Heine <sennindemokrit@gmx.net>
 *          Henrik Gramner <henrik@gramner.com>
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

#include "common.h"

#if HAVE_MMX
#include "x86/quant.h"
#endif
#if HAVE_ALTIVEC
#   include "ppc/quant.h"
#endif
#if HAVE_ARMV6
#   include "arm/quant.h"
#endif
#if HAVE_AARCH64
#   include "aarch64/quant.h"
#endif
#if HAVE_MSA
#   include "mips/quant.h"
#endif
#if HAVE_LSX
#   include "loongarch/quant.h"
#endif

#define QUANT_ONE( coef, mf, f ) \
{ \
    if( (coef) > 0 ) \
        (coef) = ((f) + (uint32_t)(coef)) * (mf) >> 16; \
    else \
        (coef) = -(int32_t)(((f) + (uint32_t)(-coef)) * (mf) >> 16); \
    nz |= (coef); \
}

static int quant_8x8( dctcoef dct[64], udctcoef mf[64], udctcoef bias[64] )
{
    int nz = 0;
    for( int i = 0; i < 64; i++ )
        QUANT_ONE( dct[i], mf[i], bias[i] );
    return !!nz;
}

static int quant_4x4( dctcoef dct[16], udctcoef mf[16], udctcoef bias[16] )
{
    int nz = 0;
    for( int i = 0; i < 16; i++ )
        QUANT_ONE( dct[i], mf[i], bias[i] );
    return !!nz;
}

static int quant_4x4x4( dctcoef dct[4][16], udctcoef mf[16], udctcoef bias[16] )
{
    int nza = 0;
    for( int j = 0; j < 4; j++ )
    {
        int nz = 0;
        for( int i = 0; i < 16; i++ )
            QUANT_ONE( dct[j][i], mf[i], bias[i] );
        nza |= (!!nz)<<j;
    }
    return nza;
}

static int quant_4x4_dc( dctcoef dct[16], int mf, int bias )
{
    int nz = 0;
    for( int i = 0; i < 16; i++ )
        QUANT_ONE( dct[i], mf, bias );
    return !!nz;
}

static int quant_2x2_dc( dctcoef dct[4], int mf, int bias )
{
    int nz = 0;
    QUANT_ONE( dct[0], mf, bias );
    QUANT_ONE( dct[1], mf, bias );
    QUANT_ONE( dct[2], mf, bias );
    QUANT_ONE( dct[3], mf, bias );
    return !!nz;
}

#define DEQUANT_SHL( x ) \
    dct[x] = ( dct[x] * dequant_mf[i_mf][x] ) * (1 << i_qbits)

#define DEQUANT_SHR( x ) \
    dct[x] = ( dct[x] * dequant_mf[i_mf][x] + f ) >> (-i_qbits)

static void dequant_4x4( dctcoef dct[16], int dequant_mf[6][16], int i_qp )
{
    const int i_mf = i_qp%6;
    const int i_qbits = i_qp/6 - 4;

    if( i_qbits >= 0 )
    {
        for( int i = 0; i < 16; i++ )
            DEQUANT_SHL( i );
    }
    else
    {
        const int f = 1 << (-i_qbits-1);
        for( int i = 0; i < 16; i++ )
            DEQUANT_SHR( i );
    }
}

static void dequant_8x8( dctcoef dct[64], int dequant_mf[6][64], int i_qp )
{
    const int i_mf = i_qp%6;
    const int i_qbits = i_qp/6 - 6;

    if( i_qbits >= 0 )
    {
        for( int i = 0; i < 64; i++ )
            DEQUANT_SHL( i );
    }
    else
    {
        const int f = 1 << (-i_qbits-1);
        for( int i = 0; i < 64; i++ )
            DEQUANT_SHR( i );
    }
}

static void dequant_4x4_dc( dctcoef dct[16], int dequant_mf[6][16], int i_qp )
{
    const int i_qbits = i_qp/6 - 6;

    if( i_qbits >= 0 )
    {
        const int i_dmf = dequant_mf[i_qp%6][0] << i_qbits;
        for( int i = 0; i < 16; i++ )
            dct[i] *= i_dmf;
    }
    else
    {
        const int i_dmf = dequant_mf[i_qp%6][0];
        const int f = 1 << (-i_qbits-1);
        for( int i = 0; i < 16; i++ )
            dct[i] = ( dct[i] * i_dmf + f ) >> (-i_qbits);
    }
}

#if HAVE_MPEG2 && !HIGH_BIT_DEPTH
static void dequant_mpeg2_inter( dctcoef dct[64], int dequant_mf[64] )
{
    int16_t sum = 0;
    VECTORIZE_LOOP
    for( int i = 0; i < 64; i++ )
    {
        int coef = dct[i];
        int sign = coef >> 31;
        int16_t v = (( coef * 2 + (sign|1) ) * dequant_mf[i] + (sign & 63)) >> 6;
        v = x264_clip3( v, -2048, 2047 );
        v = coef ? v : 0;
        dct[i] = v;
        sum ^= v;
    }
    /* mismatch control */
    dct[63] ^= 1&~sum;
}

static void coeff_clip_mpeg2( dctcoef dct[64] )
{
    VECTORIZE_LOOP
    for( int i = 0; i < 64; i++ )
        dct[i] = x264_clip3( dct[i], -2047, 2047 );
}

static void dequant_mpeg2_intra( dctcoef dct[64], int dequant_mf[64], int precision );

static int trellis_finish_mpeg2( dctcoef dct[64], dctcoef flat[64], const x264_trellis_fctx_t *f )
{
    static const uint16_t bit[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };
    int nz = 0;
    for( int j = 0; j < 64; j += 8 )
    {
        uint16_t kept = f->kept >> j & 255, nm1 = f->nm1 >> j & 255;
        uint16_t is_dc = f->intra && !j;
        int16_t dc = f->dc;
        const uint16_t *n = f->n + j;
        int16_t row[8], any = 0;
        VECTORIZE_LOOP
        for( int i = 0; i < 8; i++ )
        {
            int v = n[i] - !!(nm1 & bit[i]);
            v = X264_MIN( v, 2047 );
            v = dct[j+i] < 0 ? -v : v;
            v = kept & bit[i] ? v : 0;
            v = is_dc & bit[i] ? dc : v;
            row[i] = v;
            any |= v;
        }
        memcpy( flat+j, row, sizeof(row) );
        nz |= any;
    }
    if( !nz )
    {
        memset( dct, 0, 64 * sizeof(dctcoef) );
        return 0;
    }
    memcpy( dct, flat, 64 * sizeof(dctcoef) );
    if( f->intra )
        dequant_mpeg2_intra( dct, (int*)f->dequant_mf, 3 - f->dc_shift );
    else
        dequant_mpeg2_inter( dct, (int*)f->dequant_mf );
    return 1;
}

static void dequant_mpeg2_intra( dctcoef dct[64], int dequant_mf[64], int precision )
{
    /* Not UB since dct[0] cannot be negative. */
    int16_t dc = dct[0] << ( 3 - precision );
    int16_t sum = 0;
    VECTORIZE_LOOP
    for( int i = 0; i < 64; i++ )
    {
        int coef = dct[i];
        int16_t v = (coef * dequant_mf[i] + ((coef >> 31) & 31)) >> 5;
        v = x264_clip3( v, -2048, 2047 );
        v = i ? v : dc;
        dct[i] = v;
        sum ^= v;
    }
    /* mismatch control */
    dct[63] ^= 1&~sum;
}

/* Near-predecessor argmin for the MPEG-2 trellis C DP below (the SIMD tiers
 * implement the whole DP with the argmin inlined instead).
 * Returns the p in [lo, s) minimizing sc(p) = cost[p] + g + rl[s-1-p], writing
 * that minimum sc to *best_score. rl is indexed by run = s-1-p, which decreases
 * as p increases (the window walks rl backward); the caller bounds the window so
 * run is always in [0, MAX_VLC_RUN]. Ties resolve to the lowest p (strict-<
 * ascending), which the caller relies on to match the seeded NONE/far edges.
 * Empty window (lo >= s) returns -1 with *best_score = INF (1<<62). */
static int trellis_argmin_mpeg2( const int64_t *cost, const int64_t *rl, int64_t g,
                                 int s, int lo, int64_t *best_score )
{
    int64_t best = (int64_t)1 << 62;
    int bestp = -1;
    for( int p = lo; p < s; p++ )
    {
        int64_t sc = cost[p] + g + rl[s-1-p];
        int better = sc < best;
        best  = better ? sc : best;
        bestp = better ? p  : bestp;
    }
    *best_score = best;
    return bestp;
}

static void trellis_rate_build_mpeg2( int64_t *dst, const uint16_t *bits, int64_t lambda )
{
    for( int run = 0; run < 32; run++ )
        dst[run] = bits[run] * lambda;
}

/* MPEG-2 trellis per-position setup (C reference; SIMD-overridable). Quantizes
 * first: for each flat position f in 0..63, n = round-to-nearest quantized
 * magnitude (< 2^16: the product is formed in uint32 and shifted down by 16).
 * Returns nonzero iff any n[f] is nonzero, not counting the DC for intra (the
 * caller quantizes the intra DC itself and keeps it out of the DP, so an intra
 * block whose AC all quantize to zero needs no gains); only then is gain filled,
 * and on a zero return it is untouched.
 *
 * gain[f] and gain[64+f] are the candidate distortions for n and n-1 relative to
 * dropping the coefficient, in the forward-DCT domain (r lifted by <<3) and
 * before the <<8 that puts them in the RD domain:
 *   (abs_c - r)^2 - abs_c^2 = r * (r - 2*abs_c)
 * |r| <= 16384 after the clip and abs_c <= 32768, so this fits int32. A candidate
 * that does not exist (n == 0, or n-1 == 0) gets gain 0. n is always >= 0 so the
 * dequant rounding has no sign branch (intra: (n*dq)>>5, inter: ((2n+1)*dq)>>6,
 * clipped; deq(0)=0). Must stay bit-identical to the use in
 * x264_quant_8x8_trellis_mpeg2. */
static int trellis_setup_mpeg2( uint16_t *n, int32_t *gain, const dctcoef *dct,
                                const udctcoef *quant_mf, const udctcoef *quant_bias0,
                                const int *dequant_mf, int intra )
{
    uint16_t any = 0;
    VECTORIZE_LOOP
    for( int f = 0; f < 64; f++ )
    {
        uint32_t abs_c = abs( dct[f] );
        uint16_t q = ( quant_bias0[f] + abs_c ) * quant_mf[f] >> 16;
        n[f] = q;
        any |= intra && !f ? 0 : q;
    }
    if( !any )
        return 0;
    /* (2q+1)*dq >> 6 for inter, q*dq >> 5 for intra */
    int inter = !intra;
    VECTORIZE_LOOP
    for( int f = 0; f < 64; f++ )
    {
        int abs_c2 = 2*abs( dct[f] );
        int q = n[f];
        int dq = dequant_mf[f];
        int prod = 2*q*dq + (inter ? dq : 0);
        int rn = X264_MIN( prod >> 6, 2047 ) * 8;
        int rm = X264_MIN( (prod - 2*dq) >> 6, 2047 ) * 8;
        gain[f]    = q >= 1 ? rn * (rn - abs_c2) : 0;
        gain[64+f] = q >= 2 ? rm * (rm - abs_c2) : 0;
    }
    return 1;
}

#if ARCH_X86_64
/* quant-a.asm reads x264_trellis_dp_ctx_t fields at fixed offsets (the t_*
 * defines above trellis_dp_mpeg2 there); this fails to compile if the struct
 * layout drifts. */
typedef char x264_trellis_dp_ctx_asm_layout[
    (offsetof(x264_trellis_dp_ctx_t, gain)     == 8
  && offsetof(x264_trellis_dp_ctx_t, scan)     == 16
  && offsetof(x264_trellis_dp_ctx_t, list)     == 24
  && offsetof(x264_trellis_dp_ctx_t, cnt)      == 32
  && offsetof(x264_trellis_dp_ctx_t, first)    == 36
  && offsetof(x264_trellis_dp_ctx_t, inter)    == 40
  && offsetof(x264_trellis_dp_ctx_t, lambda)   == 48
  && offsetof(x264_trellis_dp_ctx_t, esc_lam)  == 56
  && offsetof(x264_trellis_dp_ctx_t, rate_lam) == 64
  && offsetof(x264_trellis_dp_ctx_t, max_lev)  == 72
  && offsetof(x264_trellis_dp_ctx_t, esc_row)  == 80
  && offsetof(x264_trellis_dp_ctx_t, back)     == 88
  && offsetof(x264_trellis_dp_ctx_t, lev)      == 96) ? 1 : -1];
typedef char x264_trellis_qctx_asm_layout[
    (offsetof(x264_trellis_qctx_t, quant_mf)    == 0
  && offsetof(x264_trellis_qctx_t, quant_bias0) == 8
  && offsetof(x264_trellis_qctx_t, dequant_mf)  == 16
  && offsetof(x264_trellis_qctx_t, scan)        == 24
  && offsetof(x264_trellis_qctx_t, bits)        == 32
  && offsetof(x264_trellis_qctx_t, lambda)      == 40
  && offsetof(x264_trellis_qctx_t, intra)       == 48
  && offsetof(x264_trellis_qctx_t, dc)          == 52
  && offsetof(x264_trellis_qctx_t, level)       == 56
  && offsetof(x264_trellis_qctx_t, dc_shift)    == 64) ? 1 : -1];
#endif

/* MPEG-2 trellis DP (C reference; SIMD-overridable as a whole so an asm
 * implementation can inline the argmin without per-position call overhead).
 * State = scan position of the last kept coefficient; walks the caller-built
 * candidate list, merging three predecessor classes per candidate level
 * (NONE edge, near window via argmin, far running-minimum past the VLC run
 * cap), then the terminal scan. Semantics documented at the call site in
 * x264_quant_8x8_trellis_mpeg2; tie-breaks (strict-< merges, NONE seeding)
 * are load-bearing and must match any asm implementation exactly. */
static int trellis_dp_mpeg2( const x264_trellis_dp_ctx_t *t )
{
    const int first = t->first, inter = t->inter, cnt = t->cnt;
    const int NONE = first - 1;
    const int MAX_VLC_RUN = 31;
    const int64_t INF = (int64_t)1 << 62;
    const int64_t esc_lam = t->esc_lam;
    const uint8_t *scan = t->scan, *list = t->list;
    const uint16_t *n = t->n;
    int64_t cost[64];
    for( int p = first; p < 64; p++ )
        cost[p] = INF;
    int64_t min_far = INF;   // min cost[p] over far predecessors (run > cap)
    int min_far_p = NONE;    // position owning min_far (for back-pointer recovery)
    int far_li = 0;          // next list entry to roll into the far region

    for( int li = 0; li < cnt; li++ )
    {
        int s = list[li];
        /* roll predecessors that have crossed the run cap into the far set:
         * position p is far from s when s-p-1 > cap, i.e. p < s-1-cap. Only
         * list entries hold a finite cost, so the roll walks the list. */
        for( ; far_li < li && list[far_li] < s - 1 - MAX_VLC_RUN; far_li++ )
            if( cost[list[far_li]] < min_far ) { min_far = cost[list[far_li]]; min_far_p = list[far_li]; }

        /* tables are flat-indexed: f is this scan position's flat position. */
        int f = scan[s];

        int64_t best_keep = INF;
        int best_prev = NONE, best_cand = 0;
        int p_lo = X264_MAX( first, s - 1 - MAX_VLC_RUN );
        for( int cand = 0; cand < 2; cand++ )
        {
            int L = cand == 0 ? n[f] : n[f]-1;
            if( L < 1 )
                continue;
            int64_t gain = (int64_t)t->gain[cand*64+f] << 8;
            /* rate row indexed by run; L > max_lev (always escape) uses the
             * caller-built constant row. */
            const int64_t *rl = L <= t->max_lev ? t->rate_lam[L] : t->esc_row;
            /* from NONE: run = s-first (all zeros since the block start). The
             * only divergence from the b_first=1 cost is the inter DC
             * magnitude-1 special case (run 0, |L|==1 coded in a single bit). */
            {
                int run = s - first;
                int64_t rate;
                if( inter && run == 0 && L == 1 )
                    rate = (int64_t)(1 + 1) * t->lambda;   // table B.14 special case + sign
                else
                    rate = run <= MAX_VLC_RUN ? rl[run] : esc_lam;
                int64_t sc = gain + rate;
                int better = sc < best_keep;
                best_keep = better ? sc : best_keep;
                best_prev = better ? NONE : best_prev;
                best_cand = better ? cand : best_cand;
            }
            /* near predecessors: argmin over p of cost[p] + gain + rate(s-1-p).
             * trellis_argmin_mpeg2 does a pure window argmin (strict-<
             * ascending tie-break); merge it after the NONE edge with strict <
             * so NONE wins ties. */
            int64_t near_score;
            int near_p = trellis_argmin_mpeg2( cost, rl, gain, s, p_lo, &near_score );
            if( near_p >= 0 && near_score < best_keep )
            {
                best_keep = near_score;
                best_prev = near_p;
                best_cand = cand;
            }
            /* far predecessors: run > cap, escape-coded at constant bits */
            if( min_far < INF )
            {
                int64_t sc = min_far + gain + esc_lam;
                int better = sc < best_keep;
                best_keep = better ? sc : best_keep;
                best_prev = better ? min_far_p : best_prev;
                best_cand = better ? cand : best_cand;
            }
        }

        cost[s] = best_keep;
        t->back[s] = best_prev;
        t->lev[s] = best_cand == 0 ? n[f] : n[f]-1;
    }

    /* terminal: choose the surviving path. cost[] is the gain-sum (drop
     * distortion taken out), so the all-drop path has gain 0. EOB is paid only
     * when >=1 coef is kept (inter); for intra the block is always coded (DC),
     * so EOB is a constant and omitted. */
    int64_t best = 0; // all coefficients dropped (gain 0)
    int best_last = NONE;
    for( int li = 0; li < cnt; li++ )
    {
        int p = list[li];
        int64_t sc = cost[p] + (inter ? 2 * t->lambda : 0); // EOB = 2 bits
        if( sc < best )
        {
            best = sc;
            best_last = p;
        }
    }
    return best_last;
}

/* trellis_dp_mpeg2 over list entries only, for short lists. Lane 0 is NONE,
 * lane j+1 list entry j; keys are cost<<8 | cand<<7 | far<<6 | lane, so the
 * minimum keeps the reference merge order. Rates and lambda come scaled by 256. */
static int trellis_dp_list_mpeg2( const x264_trellis_dp_ctx_t *t )
{
    const int first = t->first, inter = t->inter, cnt = t->cnt, max_lev = t->max_lev;
    const uint8_t *scan = t->scan, *list = t->list;
    const uint16_t *n = t->n;
    const int32_t *gain = t->gain;
    const int64_t (*rate)[32] = t->rate_lam;
    const int64_t *esc_row = t->esc_row;
    const int64_t esc_key = t->esc_lam, lam = t->lambda;
    int64_t key[65];
    int pos[65];
    uint8_t meta[64];
    key[0] = 0;
    pos[0] = first - 1;
    /* Lanes below jf are far: they all pay the escape rate, so only their
     * minimum key matters. Keys are distinct per path, so the order of the
     * min does not change the result. */
    int jf = 1;
    int64_t far_min = INT64_MAX;
    for( int li = 0; li < cnt; li++ )
    {
        int s = list[li], f = scan[s], nf = n[f];
        while( jf <= li && s - 1 - pos[jf] > 31 )
        {
            far_min = key[jf] < far_min ? key[jf] : far_min;
            jf++;
        }
        int64_t best = INT64_MAX;
        int run0 = s - first;
        int ncand = 1 + (nf >= 2);
        const int64_t *rl[2];
        int64_t g[2];
        for( int c = 0; c < ncand; c++ )
        {
            int L = nf - c;
            rl[c] = L <= max_lev ? rate[L] : esc_row;
            g[c] = ((int64_t)gain[c*64+f] << 16) + (c << 7);
            int64_t r0 = run0 <= 31 ? rl[c][run0] : esc_key;
            if( inter && run0 == 0 && L == 1 )
                r0 = 2 * lam; // table B.14 first coefficient
            int64_t k = g[c] + r0;
            best = k < best ? k : best;
        }
        int64_t gmin = ncand == 2 && g[1] < g[0] ? g[1] : g[0];
        if( far_min != INT64_MAX )
        {
            int64_t k = far_min + gmin + esc_key + 64;
            best = k < best ? k : best;
        }
        const int64_t *rs0 = rl[0] + s - 1;
        if( ncand == 2 )
        {
            const int64_t *rs1 = rl[1] + s - 1;
            for( int lane = jf; lane <= li; lane++ )
            {
                int64_t e0 = g[0] + rs0[-pos[lane]], e1 = g[1] + rs1[-pos[lane]];
                int64_t k = key[lane] + (e1 < e0 ? e1 : e0);
                best = k < best ? k : best;
            }
        }
        else
            for( int lane = jf; lane <= li; lane++ )
            {
                int64_t k = key[lane] + g[0] + rs0[-pos[lane]];
                best = k < best ? k : best;
            }
        meta[li] = best & 255;
        key[li+1] = (best & ~(int64_t)255) | (li+1);
        pos[li+1] = s;
    }
    for( int li = 0; li < cnt; li++ )
    {
        int s = list[li], prev = meta[li] & 63;
        t->back[s] = prev ? list[prev-1] : first - 1;
        t->lev[s] = n[scan[s]] - (meta[li] >> 7);
    }
    int64_t eob_key = inter ? 2 * lam : 0;
    int64_t tb = 0;
    for( int lane = 1; lane <= cnt; lane++ )
    {
        int64_t k = key[lane] + eob_key;
        tb = k < tb ? k : tb;
    }
    int lane = tb & 127;
    return lane ? list[lane-1] : first - 1;
}

/* Scan-order candidate-list build (C reference; SIMD-overridable): list all
 * scan positions whose flat coefficient has a nonzero candidate magnitude.
 * Entries past the returned count are undefined (the caller reads only cnt).
 * Covers all 64 scan positions; the intra caller trims a leading DC entry. */
static int trellis_list_mpeg2( uint8_t *list, const uint16_t *n, const uint8_t *scan )
{
    int cnt = 0;
    for( int s = 0; s < 64; s++ )
    {
        list[cnt] = s;
        cnt += !!n[scan[s]];
    }
    return cnt;
}
#endif /* HAVE_MPEG2 && !HIGH_BIT_DEPTH */

#define IDCT_DEQUANT_2X4_START \
    int a0 = dct[0] + dct[1]; \
    int a1 = dct[2] + dct[3]; \
    int a2 = dct[4] + dct[5]; \
    int a3 = dct[6] + dct[7]; \
    int a4 = dct[0] - dct[1]; \
    int a5 = dct[2] - dct[3]; \
    int a6 = dct[4] - dct[5]; \
    int a7 = dct[6] - dct[7]; \
    int b0 = a0 + a1; \
    int b1 = a2 + a3; \
    int b2 = a4 + a5; \
    int b3 = a6 + a7; \
    int b4 = a0 - a1; \
    int b5 = a2 - a3; \
    int b6 = a4 - a5; \
    int b7 = a6 - a7;

static void idct_dequant_2x4_dc( dctcoef dct[8], dctcoef dct4x4[8][16], int dequant_mf[6][16], int i_qp )
{
    IDCT_DEQUANT_2X4_START
    int dmf = dequant_mf[i_qp%6][0] << i_qp/6;
    dct4x4[0][0] = ((b0 + b1) * dmf + 32) >> 6;
    dct4x4[1][0] = ((b2 + b3) * dmf + 32) >> 6;
    dct4x4[2][0] = ((b0 - b1) * dmf + 32) >> 6;
    dct4x4[3][0] = ((b2 - b3) * dmf + 32) >> 6;
    dct4x4[4][0] = ((b4 - b5) * dmf + 32) >> 6;
    dct4x4[5][0] = ((b6 - b7) * dmf + 32) >> 6;
    dct4x4[6][0] = ((b4 + b5) * dmf + 32) >> 6;
    dct4x4[7][0] = ((b6 + b7) * dmf + 32) >> 6;
}

static void idct_dequant_2x4_dconly( dctcoef dct[8], int dequant_mf[6][16], int i_qp )
{
    IDCT_DEQUANT_2X4_START
    int dmf = dequant_mf[i_qp%6][0] << i_qp/6;
    dct[0] = ((b0 + b1) * dmf + 32) >> 6;
    dct[1] = ((b2 + b3) * dmf + 32) >> 6;
    dct[2] = ((b0 - b1) * dmf + 32) >> 6;
    dct[3] = ((b2 - b3) * dmf + 32) >> 6;
    dct[4] = ((b4 - b5) * dmf + 32) >> 6;
    dct[5] = ((b6 - b7) * dmf + 32) >> 6;
    dct[6] = ((b4 + b5) * dmf + 32) >> 6;
    dct[7] = ((b6 + b7) * dmf + 32) >> 6;
}

static ALWAYS_INLINE void optimize_chroma_idct_dequant_2x4( dctcoef out[8], dctcoef dct[8], int dmf )
{
    IDCT_DEQUANT_2X4_START
    out[0] = ((b0 + b1) * dmf + 2080) >> 6; /* 2080 = 32 + (32<<6) */
    out[1] = ((b2 + b3) * dmf + 2080) >> 6;
    out[2] = ((b0 - b1) * dmf + 2080) >> 6;
    out[3] = ((b2 - b3) * dmf + 2080) >> 6;
    out[4] = ((b4 - b5) * dmf + 2080) >> 6;
    out[5] = ((b6 - b7) * dmf + 2080) >> 6;
    out[6] = ((b4 + b5) * dmf + 2080) >> 6;
    out[7] = ((b6 + b7) * dmf + 2080) >> 6;
}
#undef IDCT_DEQUANT_2X4_START

static ALWAYS_INLINE void optimize_chroma_idct_dequant_2x2( dctcoef out[4], dctcoef dct[4], int dmf )
{
    int d0 = dct[0] + dct[1];
    int d1 = dct[2] + dct[3];
    int d2 = dct[0] - dct[1];
    int d3 = dct[2] - dct[3];
    out[0] = ((d0 + d1) * dmf >> 5) + 32;
    out[1] = ((d0 - d1) * dmf >> 5) + 32;
    out[2] = ((d2 + d3) * dmf >> 5) + 32;
    out[3] = ((d2 - d3) * dmf >> 5) + 32;
}

static ALWAYS_INLINE int optimize_chroma_round( dctcoef *ref, dctcoef *dct, int dequant_mf, int chroma422 )
{
    dctcoef out[8];

    if( chroma422 )
        optimize_chroma_idct_dequant_2x4( out, dct, dequant_mf );
    else
        optimize_chroma_idct_dequant_2x2( out, dct, dequant_mf );

    int sum = 0;
    for( int i = 0; i < (chroma422?8:4); i++ )
        sum |= ref[i] ^ out[i];
    return sum >> 6;
}

static ALWAYS_INLINE int optimize_chroma_dc_internal( dctcoef *dct, int dequant_mf, int chroma422 )
{
    /* dequant_mf = h->dequant4_mf[CQM_4IC + b_inter][i_qp%6][0] << i_qp/6, max 32*64 */
    dctcoef dct_orig[8];
    int coeff, nz;

    if( chroma422 )
        optimize_chroma_idct_dequant_2x4( dct_orig, dct, dequant_mf );
    else
        optimize_chroma_idct_dequant_2x2( dct_orig, dct, dequant_mf );

    /* If the DC coefficients already round to zero, terminate early. */
    int sum = 0;
    for( int i = 0; i < (chroma422?8:4); i++ )
        sum |= dct_orig[i];
    if( !(sum >> 6) )
        return 0;

    /* Start with the highest frequency coefficient... is this the best option? */
    for( nz = 0, coeff = (chroma422?7:3); coeff >= 0; coeff-- )
    {
        int level = dct[coeff];
        int sign = level>>31 | 1; /* dct[coeff] < 0 ? -1 : 1 */

        while( level )
        {
            dct[coeff] = level - sign;
            if( optimize_chroma_round( dct_orig, dct, dequant_mf, chroma422 ) )
            {
                nz = 1;
                dct[coeff] = level;
                break;
            }
            level -= sign;
        }
    }

    return nz;
}

static int optimize_chroma_2x2_dc( dctcoef dct[4], int dequant_mf )
{
    return optimize_chroma_dc_internal( dct, dequant_mf, 0 );
}

static int optimize_chroma_2x4_dc( dctcoef dct[8], int dequant_mf )
{
    return optimize_chroma_dc_internal( dct, dequant_mf, 1 );
}

static void denoise_dct( dctcoef *dct, uint32_t *sum, udctcoef *offset, int size )
{
    for( int i = 0; i < size; i++ )
    {
        int level = dct[i];
        int sign = level>>31;
        level = (level+sign)^sign;
        sum[i] += level;
        level -= offset[i];
        dct[i] = level<0 ? 0 : (level^sign)-sign;
    }
}

/* (ref: JVT-B118)
 * x264_mb_decimate_score: given dct coeffs it returns a score to see if we could empty this dct coeffs
 * to 0 (low score means set it to null)
 * Used in inter macroblock (luma and chroma)
 *  luma: for a 8x8 block: if score < 4 -> null
 *        for the complete mb: if score < 6 -> null
 *  chroma: for the complete mb: if score < 7 -> null
 */

static ALWAYS_INLINE int decimate_score_internal( dctcoef *dct, int i_max )
{
    const uint8_t *ds_table = (i_max == 64) ? x264_decimate_table8 : x264_decimate_table4;
    int i_score = 0;
    int idx = i_max - 1;

    while( idx >= 0 && dct[idx] == 0 )
        idx--;
    while( idx >= 0 )
    {
        int i_run;

        if( (unsigned)(dct[idx--] + 1) > 2 )
            return 9;

        i_run = 0;
        while( idx >= 0 && dct[idx] == 0 )
        {
            idx--;
            i_run++;
        }
        i_score += ds_table[i_run];
    }

    return i_score;
}

static int decimate_score15( dctcoef *dct )
{
    return decimate_score_internal( dct+1, 15 );
}
static int decimate_score16( dctcoef *dct )
{
    return decimate_score_internal( dct, 16 );
}
static int decimate_score64( dctcoef *dct )
{
    return decimate_score_internal( dct, 64 );
}

#define last(num)\
static int coeff_last##num( dctcoef *l )\
{\
    int i_last = num-1;\
    while( i_last >= 0 && l[i_last] == 0 )\
        i_last--;\
    return i_last;\
}

last(4)
last(8)
last(15)
last(16)
last(64)

#define level_run(num)\
static int coeff_level_run##num( dctcoef *dct, x264_run_level_t *runlevel )\
{\
    int i_last = runlevel->last = coeff_last##num(dct);\
    int i_total = 0;\
    int mask = 0;\
    do\
    {\
        runlevel->level[i_total++] = dct[i_last];\
        mask |= 1 << (i_last);\
        while( --i_last >= 0 && dct[i_last] == 0 );\
    } while( i_last >= 0 );\
    runlevel->mask = mask;\
    return i_total;\
}

level_run(4)
level_run(8)
level_run(15)
level_run(16)
#if HAVE_MPEG2 && !HIGH_BIT_DEPTH
static int coeff_level_run64( dctcoef *dct, x264_run_level_t *runlevel )
{
    int i_last = runlevel->last = coeff_last64(dct);
    int i_total = 0;
    uint64_t mask = 0;
    while( i_last >= 0 )
    {
        runlevel->level[i_total++] = dct[i_last];
        mask |= 1ULL << (i_last & 63);
        while( --i_last >= 0 && dct[i_last] == 0 );
    }
    runlevel->mask64 = mask;
    return i_total;
}
#endif

#if ARCH_X86_64
#define INIT_TRELLIS(cpu)\
    pf->trellis_cabac_4x4 = x264_trellis_cabac_4x4_##cpu;\
    pf->trellis_cabac_8x8 = x264_trellis_cabac_8x8_##cpu;\
    pf->trellis_cabac_4x4_psy = x264_trellis_cabac_4x4_psy_##cpu;\
    pf->trellis_cabac_8x8_psy = x264_trellis_cabac_8x8_psy_##cpu;\
    pf->trellis_cabac_dc = x264_trellis_cabac_dc_##cpu;\
    pf->trellis_cabac_chroma_422_dc = x264_trellis_cabac_chroma_422_dc_##cpu;
#else
#define INIT_TRELLIS(...)
#endif

void x264_quant_init( x264_t *h, uint32_t cpu, x264_quant_function_t *pf )
{
    pf->quant_8x8 = quant_8x8;
    pf->quant_4x4 = quant_4x4;
    pf->quant_4x4x4 = quant_4x4x4;
    pf->quant_4x4_dc = quant_4x4_dc;
    pf->quant_2x2_dc = quant_2x2_dc;

    pf->dequant_4x4 = dequant_4x4;
    pf->dequant_4x4_dc = dequant_4x4_dc;
    pf->dequant_8x8 = dequant_8x8;

    pf->idct_dequant_2x4_dc = idct_dequant_2x4_dc;
    pf->idct_dequant_2x4_dconly = idct_dequant_2x4_dconly;

    pf->optimize_chroma_2x2_dc = optimize_chroma_2x2_dc;
    pf->optimize_chroma_2x4_dc = optimize_chroma_2x4_dc;

    pf->denoise_dct = denoise_dct;
    pf->decimate_score15 = decimate_score15;
    pf->decimate_score16 = decimate_score16;
    pf->decimate_score64 = decimate_score64;

    pf->coeff_last4 = coeff_last4;
    pf->coeff_last8 = coeff_last8;
    pf->coeff_last[  DCT_LUMA_AC] = coeff_last15;
    pf->coeff_last[ DCT_LUMA_4x4] = coeff_last16;
    pf->coeff_last[ DCT_LUMA_8x8] = coeff_last64;
    pf->coeff_level_run4 = coeff_level_run4;
    pf->coeff_level_run8 = coeff_level_run8;
    pf->coeff_level_run[  DCT_LUMA_AC] = coeff_level_run15;
    pf->coeff_level_run[ DCT_LUMA_4x4] = coeff_level_run16;

#if HAVE_MPEG2 && !HIGH_BIT_DEPTH
    pf->dequant_mpeg2_intra = dequant_mpeg2_intra;
    pf->dequant_mpeg2_inter = dequant_mpeg2_inter;
    pf->coeff_clip_mpeg2 = coeff_clip_mpeg2;
    pf->coeff_level_run[ DCT_LUMA_8x8] = coeff_level_run64;
    pf->trellis_rate_build_mpeg2 = trellis_rate_build_mpeg2;
    pf->trellis_setup_mpeg2 = trellis_setup_mpeg2;
    pf->trellis_dp_mpeg2 = trellis_dp_mpeg2;
    pf->trellis_dp_small_mpeg2 = NULL;
    pf->trellis_list_mpeg2 = trellis_list_mpeg2;
    pf->trellis_8x8_mpeg2 = NULL;
    pf->trellis_finish_mpeg2 = trellis_finish_mpeg2;
    pf->trellis_8x8_mpeg2_x2 = NULL;
#endif

#if HIGH_BIT_DEPTH
#if HAVE_MMX
    INIT_TRELLIS( sse2 );
    if( cpu&X264_CPU_MMX2 )
    {
#if ARCH_X86
        pf->denoise_dct = x264_denoise_dct_mmx;
        pf->coeff_last8 = x264_coeff_last8_mmx2;
        pf->coeff_last[  DCT_LUMA_AC] = x264_coeff_last15_mmx2;
        pf->coeff_last[ DCT_LUMA_4x4] = x264_coeff_last16_mmx2;
        pf->coeff_last[ DCT_LUMA_8x8] = x264_coeff_last64_mmx2;
        pf->coeff_level_run8 = x264_coeff_level_run8_mmx2;
        pf->coeff_level_run[  DCT_LUMA_AC] = x264_coeff_level_run15_mmx2;
        pf->coeff_level_run[ DCT_LUMA_4x4] = x264_coeff_level_run16_mmx2;
#endif
        pf->coeff_last4 = x264_coeff_last4_mmx2;
        pf->coeff_level_run4 = x264_coeff_level_run4_mmx2;
    }
    if( cpu&X264_CPU_SSE2 )
    {
        pf->quant_4x4 = x264_quant_4x4_sse2;
        pf->quant_4x4x4 = x264_quant_4x4x4_sse2;
        pf->quant_8x8 = x264_quant_8x8_sse2;
        pf->quant_2x2_dc = x264_quant_2x2_dc_sse2;
        pf->quant_4x4_dc = x264_quant_4x4_dc_sse2;
        pf->dequant_4x4 = x264_dequant_4x4_sse2;
        pf->dequant_8x8 = x264_dequant_8x8_sse2;
        pf->dequant_4x4_dc = x264_dequant_4x4dc_sse2;
        pf->idct_dequant_2x4_dc = x264_idct_dequant_2x4_dc_sse2;
        pf->idct_dequant_2x4_dconly = x264_idct_dequant_2x4_dconly_sse2;
        pf->denoise_dct = x264_denoise_dct_sse2;
        pf->decimate_score15 = x264_decimate_score15_sse2;
        pf->decimate_score16 = x264_decimate_score16_sse2;
        pf->decimate_score64 = x264_decimate_score64_sse2;
        pf->coeff_last8 = x264_coeff_last8_sse2;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_sse2;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_sse2;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_sse2;
        pf->coeff_level_run8 = x264_coeff_level_run8_sse2;
        pf->coeff_level_run[ DCT_LUMA_AC] = x264_coeff_level_run15_sse2;
        pf->coeff_level_run[DCT_LUMA_4x4] = x264_coeff_level_run16_sse2;
    }
    if( cpu&X264_CPU_LZCNT )
    {
        pf->coeff_last4 = x264_coeff_last4_lzcnt;
        pf->coeff_last8 = x264_coeff_last8_lzcnt;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_lzcnt;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_lzcnt;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_lzcnt;
        pf->coeff_level_run4 = x264_coeff_level_run4_lzcnt;
        pf->coeff_level_run8 = x264_coeff_level_run8_lzcnt;
        pf->coeff_level_run[ DCT_LUMA_AC] = x264_coeff_level_run15_lzcnt;
        pf->coeff_level_run[DCT_LUMA_4x4] = x264_coeff_level_run16_lzcnt;
    }
    if( cpu&X264_CPU_SSSE3 )
    {
        pf->quant_4x4 = x264_quant_4x4_ssse3;
        pf->quant_4x4x4 = x264_quant_4x4x4_ssse3;
        pf->quant_8x8 = x264_quant_8x8_ssse3;
        pf->quant_2x2_dc = x264_quant_2x2_dc_ssse3;
        pf->quant_4x4_dc = x264_quant_4x4_dc_ssse3;
        pf->denoise_dct = x264_denoise_dct_ssse3;
        pf->decimate_score15 = x264_decimate_score15_ssse3;
        pf->decimate_score16 = x264_decimate_score16_ssse3;
        pf->decimate_score64 = x264_decimate_score64_ssse3;
        INIT_TRELLIS( ssse3 );
    }
    if( cpu&X264_CPU_SSE4 )
    {
        pf->quant_2x2_dc = x264_quant_2x2_dc_sse4;
        pf->quant_4x4_dc = x264_quant_4x4_dc_sse4;
        pf->quant_4x4 = x264_quant_4x4_sse4;
        pf->quant_4x4x4 = x264_quant_4x4x4_sse4;
        pf->quant_8x8 = x264_quant_8x8_sse4;
    }
    if( cpu&X264_CPU_AVX )
    {
        pf->idct_dequant_2x4_dc = x264_idct_dequant_2x4_dc_avx;
        pf->idct_dequant_2x4_dconly = x264_idct_dequant_2x4_dconly_avx;
        pf->denoise_dct = x264_denoise_dct_avx;
    }
    if( cpu&X264_CPU_XOP )
    {
        pf->dequant_4x4_dc = x264_dequant_4x4dc_xop;
        if( h->param.i_cqm_preset != X264_CQM_FLAT )
        {
            pf->dequant_4x4 = x264_dequant_4x4_xop;
            pf->dequant_8x8 = x264_dequant_8x8_xop;
        }
    }
    if( cpu&X264_CPU_AVX2 )
    {
        pf->quant_4x4 = x264_quant_4x4_avx2;
        pf->quant_4x4_dc = x264_quant_4x4_dc_avx2;
        pf->quant_8x8 = x264_quant_8x8_avx2;
        pf->quant_4x4x4 = x264_quant_4x4x4_avx2;
        pf->dequant_4x4 = x264_dequant_4x4_avx2;
        pf->dequant_8x8 = x264_dequant_8x8_avx2;
        pf->dequant_4x4_dc = x264_dequant_4x4dc_avx2;
        pf->denoise_dct = x264_denoise_dct_avx2;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_avx2;
    }
    if( cpu&X264_CPU_AVX512 )
    {
        pf->dequant_4x4 = x264_dequant_4x4_avx512;
        pf->dequant_8x8 = x264_dequant_8x8_avx512;
        pf->decimate_score15 = x264_decimate_score15_avx512;
        pf->decimate_score16 = x264_decimate_score16_avx512;
        pf->decimate_score64 = x264_decimate_score64_avx512;
        pf->coeff_last4 = x264_coeff_last4_avx512;
        pf->coeff_last8 = x264_coeff_last8_avx512;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_avx512;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_avx512;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_avx512;
    }
#endif // HAVE_MMX
#if HAVE_AARCH64

    if( cpu&X264_CPU_NEON )
    {
        pf->quant_2x2_dc   = x264_quant_2x2_dc_neon;
        pf->quant_4x4_dc   = x264_quant_4x4_dc_neon;
        pf->quant_4x4      = x264_quant_4x4_neon;
        pf->quant_4x4x4    = x264_quant_4x4x4_neon;
        pf->quant_8x8      = x264_quant_8x8_neon;

        pf->dequant_4x4    = x264_dequant_4x4_neon;
        pf->dequant_8x8    = x264_dequant_8x8_neon;
        pf->dequant_4x4_dc = x264_dequant_4x4_dc_neon;

        pf->decimate_score15 = x264_decimate_score15_neon;
        pf->decimate_score16 = x264_decimate_score16_neon;
        pf->decimate_score64 = x264_decimate_score64_neon;

        pf->coeff_last4              = x264_coeff_last4_neon;
        pf->coeff_last8              = x264_coeff_last8_neon;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_neon;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_neon;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_neon;
        pf->coeff_level_run4         = x264_coeff_level_run4_neon;
        pf->coeff_level_run8         = x264_coeff_level_run8_neon;
        pf->coeff_level_run[  DCT_LUMA_AC] = x264_coeff_level_run15_neon;
        pf->coeff_level_run[ DCT_LUMA_4x4] = x264_coeff_level_run16_neon;

        pf->denoise_dct = x264_denoise_dct_neon;
    }

#endif // HAVE_AARCH64
#else // !HIGH_BIT_DEPTH
#if HAVE_MMX
    INIT_TRELLIS( sse2 );
    if( cpu&X264_CPU_MMX )
    {
#if ARCH_X86
        pf->dequant_4x4 = x264_dequant_4x4_mmx;
        pf->dequant_4x4_dc = x264_dequant_4x4dc_mmx2;
        pf->dequant_8x8 = x264_dequant_8x8_mmx;
        if( h->param.i_cqm_preset == X264_CQM_FLAT )
        {
            pf->dequant_4x4 = x264_dequant_4x4_flat16_mmx;
            pf->dequant_8x8 = x264_dequant_8x8_flat16_mmx;
        }
        pf->denoise_dct = x264_denoise_dct_mmx;
#endif
    }

    if( cpu&X264_CPU_MMX2 )
    {
        pf->quant_2x2_dc = x264_quant_2x2_dc_mmx2;
#if ARCH_X86
        pf->quant_4x4 = x264_quant_4x4_mmx2;
        pf->quant_8x8 = x264_quant_8x8_mmx2;
        pf->quant_4x4_dc = x264_quant_4x4_dc_mmx2;
        pf->coeff_last[  DCT_LUMA_AC] = x264_coeff_last15_mmx2;
        pf->coeff_last[ DCT_LUMA_4x4] = x264_coeff_last16_mmx2;
        pf->coeff_last[ DCT_LUMA_8x8] = x264_coeff_last64_mmx2;
        pf->coeff_level_run[  DCT_LUMA_AC] = x264_coeff_level_run15_mmx2;
        pf->coeff_level_run[ DCT_LUMA_4x4] = x264_coeff_level_run16_mmx2;
#endif
        pf->coeff_last4 = x264_coeff_last4_mmx2;
        pf->coeff_last8 = x264_coeff_last8_mmx2;
        pf->coeff_level_run4 = x264_coeff_level_run4_mmx2;
        pf->coeff_level_run8 = x264_coeff_level_run8_mmx2;
    }

    if( cpu&X264_CPU_SSE2 )
    {
        pf->quant_4x4_dc = x264_quant_4x4_dc_sse2;
        pf->quant_4x4 = x264_quant_4x4_sse2;
        pf->quant_4x4x4 = x264_quant_4x4x4_sse2;
        pf->quant_8x8 = x264_quant_8x8_sse2;
        pf->dequant_4x4 = x264_dequant_4x4_sse2;
        pf->dequant_4x4_dc = x264_dequant_4x4dc_sse2;
        pf->dequant_8x8 = x264_dequant_8x8_sse2;
        if( h->param.i_cqm_preset == X264_CQM_FLAT )
        {
            pf->dequant_4x4 = x264_dequant_4x4_flat16_sse2;
            pf->dequant_8x8 = x264_dequant_8x8_flat16_sse2;
        }
        pf->idct_dequant_2x4_dc = x264_idct_dequant_2x4_dc_sse2;
        pf->idct_dequant_2x4_dconly = x264_idct_dequant_2x4_dconly_sse2;
        pf->optimize_chroma_2x2_dc = x264_optimize_chroma_2x2_dc_sse2;
        pf->denoise_dct = x264_denoise_dct_sse2;
        pf->decimate_score15 = x264_decimate_score15_sse2;
        pf->decimate_score16 = x264_decimate_score16_sse2;
        pf->decimate_score64 = x264_decimate_score64_sse2;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_sse2;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_sse2;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_sse2;
        pf->coeff_level_run[ DCT_LUMA_AC] = x264_coeff_level_run15_sse2;
        pf->coeff_level_run[DCT_LUMA_4x4] = x264_coeff_level_run16_sse2;
#if HAVE_MPEG2 && ARCH_X86_64
        pf->coeff_level_run[DCT_LUMA_8x8] = x264_coeff_level_run64_sse2;
#endif
#if HAVE_MPEG2
        pf->dequant_mpeg2_inter = x264_dequant_mpeg2_inter_sse2;
        pf->dequant_mpeg2_intra = x264_dequant_mpeg2_intra_sse2;
        pf->coeff_clip_mpeg2 = x264_coeff_clip_mpeg2_sse2;
#endif
    }

    if( cpu&X264_CPU_LZCNT )
    {
        pf->coeff_last4 = x264_coeff_last4_lzcnt;
        pf->coeff_last8 = x264_coeff_last8_lzcnt;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_lzcnt;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_lzcnt;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_lzcnt;
        pf->coeff_level_run4 = x264_coeff_level_run4_lzcnt;
        pf->coeff_level_run8 = x264_coeff_level_run8_lzcnt;
        pf->coeff_level_run[ DCT_LUMA_AC] = x264_coeff_level_run15_lzcnt;
        pf->coeff_level_run[DCT_LUMA_4x4] = x264_coeff_level_run16_lzcnt;
#if HAVE_MPEG2 && ARCH_X86_64
        pf->coeff_level_run[DCT_LUMA_8x8] = x264_coeff_level_run64_lzcnt;
#endif
    }

    if( cpu&X264_CPU_SSSE3 )
    {
        pf->quant_2x2_dc = x264_quant_2x2_dc_ssse3;
        pf->quant_4x4_dc = x264_quant_4x4_dc_ssse3;
        pf->quant_4x4 = x264_quant_4x4_ssse3;
        pf->quant_4x4x4 = x264_quant_4x4x4_ssse3;
        pf->quant_8x8 = x264_quant_8x8_ssse3;
        pf->optimize_chroma_2x2_dc = x264_optimize_chroma_2x2_dc_ssse3;
        pf->denoise_dct = x264_denoise_dct_ssse3;
        pf->decimate_score15 = x264_decimate_score15_ssse3;
        pf->decimate_score16 = x264_decimate_score16_ssse3;
        pf->decimate_score64 = x264_decimate_score64_ssse3;
        INIT_TRELLIS( ssse3 );
        pf->coeff_level_run4 = x264_coeff_level_run4_ssse3;
        pf->coeff_level_run8 = x264_coeff_level_run8_ssse3;
        pf->coeff_level_run[ DCT_LUMA_AC] = x264_coeff_level_run15_ssse3;
        pf->coeff_level_run[DCT_LUMA_4x4] = x264_coeff_level_run16_ssse3;
#if HAVE_MPEG2 && ARCH_X86_64
        pf->coeff_level_run[DCT_LUMA_8x8] = x264_coeff_level_run64_ssse3;
#endif
        if( cpu&X264_CPU_LZCNT )
        {
            pf->coeff_level_run4 = x264_coeff_level_run4_ssse3_lzcnt;
            pf->coeff_level_run8 = x264_coeff_level_run8_ssse3_lzcnt;
            pf->coeff_level_run[ DCT_LUMA_AC] = x264_coeff_level_run15_ssse3_lzcnt;
            pf->coeff_level_run[DCT_LUMA_4x4] = x264_coeff_level_run16_ssse3_lzcnt;
        }
    }

    if( cpu&X264_CPU_SSE4 )
    {
        pf->quant_4x4_dc = x264_quant_4x4_dc_sse4;
        pf->quant_4x4 = x264_quant_4x4_sse4;
        pf->quant_8x8 = x264_quant_8x8_sse4;
        pf->optimize_chroma_2x2_dc = x264_optimize_chroma_2x2_dc_sse4;
    }

#if HAVE_MPEG2 && ARCH_X86_64
    if( cpu&X264_CPU_SSE42 )
    {
        pf->trellis_dp_mpeg2 = x264_trellis_dp_mpeg2_sse42;
        pf->trellis_dp_small_mpeg2 = trellis_dp_list_mpeg2;
        pf->trellis_rate_build_mpeg2 = x264_trellis_rate_build_mpeg2_sse42;
        pf->trellis_setup_mpeg2 = x264_trellis_setup_mpeg2_sse42;
    }
#endif

    if( cpu&X264_CPU_AVX )
    {
        pf->dequant_4x4_dc = x264_dequant_4x4dc_avx;
        if( h->param.i_cqm_preset != X264_CQM_FLAT )
        {
            pf->dequant_4x4 = x264_dequant_4x4_avx;
            pf->dequant_8x8 = x264_dequant_8x8_avx;
        }
        pf->idct_dequant_2x4_dc = x264_idct_dequant_2x4_dc_avx;
        pf->idct_dequant_2x4_dconly = x264_idct_dequant_2x4_dconly_avx;
        pf->optimize_chroma_2x2_dc = x264_optimize_chroma_2x2_dc_avx;
        pf->denoise_dct = x264_denoise_dct_avx;
#if HAVE_MPEG2
        pf->dequant_mpeg2_inter = x264_dequant_mpeg2_inter_avx;
        pf->dequant_mpeg2_intra = x264_dequant_mpeg2_intra_avx;
#endif
    }

    if( cpu&X264_CPU_XOP )
    {
        if( h->param.i_cqm_preset != X264_CQM_FLAT )
        {
            pf->dequant_4x4 = x264_dequant_4x4_xop;
            pf->dequant_8x8 = x264_dequant_8x8_xop;
        }
    }

    if( cpu&X264_CPU_AVX2 )
    {
        pf->quant_4x4 = x264_quant_4x4_avx2;
        pf->quant_4x4_dc = x264_quant_4x4_dc_avx2;
        pf->quant_8x8 = x264_quant_8x8_avx2;
        pf->quant_4x4x4 = x264_quant_4x4x4_avx2;
        pf->dequant_4x4 = x264_dequant_4x4_avx2;
        pf->dequant_8x8 = x264_dequant_8x8_avx2;
        pf->dequant_4x4_dc = x264_dequant_4x4dc_avx2;
        if( h->param.i_cqm_preset == X264_CQM_FLAT )
        {
            pf->dequant_4x4 = x264_dequant_4x4_flat16_avx2;
            pf->dequant_8x8 = x264_dequant_8x8_flat16_avx2;
        }
        pf->decimate_score64 = x264_decimate_score64_avx2;
        pf->denoise_dct = x264_denoise_dct_avx2;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_avx2;
        pf->coeff_level_run[ DCT_LUMA_AC] = x264_coeff_level_run15_avx2;
        pf->coeff_level_run[DCT_LUMA_4x4] = x264_coeff_level_run16_avx2;
#if HAVE_MPEG2 && ARCH_X86_64
        pf->coeff_level_run[DCT_LUMA_8x8] = x264_coeff_level_run64_avx2;
#endif
#if HAVE_MPEG2
        pf->dequant_mpeg2_inter = x264_dequant_mpeg2_inter_avx2;
        pf->dequant_mpeg2_intra = x264_dequant_mpeg2_intra_avx2;
        pf->coeff_clip_mpeg2 = x264_coeff_clip_mpeg2_avx2;
#if ARCH_X86_64
        pf->trellis_dp_mpeg2 = x264_trellis_dp_mpeg2_avx2;
        pf->trellis_list_mpeg2 = x264_trellis_list_mpeg2_avx2;
        pf->trellis_dp_small_mpeg2 = trellis_dp_list_mpeg2;
        pf->trellis_finish_mpeg2 = x264_trellis_finish_mpeg2_avx2;
        pf->trellis_rate_build_mpeg2 = x264_trellis_rate_build_mpeg2_avx2;
        pf->trellis_setup_mpeg2 = x264_trellis_setup_mpeg2_avx2;
#endif
#endif
    }
    if( cpu&X264_CPU_AVX512 )
    {
        if( h->param.i_cqm_preset == X264_CQM_FLAT )
            pf->dequant_8x8 = x264_dequant_8x8_flat16_avx512;
        else
        {
            pf->dequant_4x4 = x264_dequant_4x4_avx512;
            pf->dequant_8x8 = x264_dequant_8x8_avx512;
        }
        pf->decimate_score15 = x264_decimate_score15_avx512;
        pf->decimate_score16 = x264_decimate_score16_avx512;
        pf->decimate_score64 = x264_decimate_score64_avx512;
        pf->coeff_last8 = x264_coeff_last8_avx512;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_avx512;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_avx512;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_avx512;
#if HAVE_MPEG2 && ARCH_X86_64
        pf->coeff_level_run[DCT_LUMA_8x8] = x264_coeff_level_run64_avx512;
        pf->trellis_rate_build_mpeg2 = x264_trellis_rate_build_mpeg2_avx512;
        pf->trellis_setup_mpeg2 = x264_trellis_setup_mpeg2_avx512;
        pf->trellis_dp_mpeg2 = x264_trellis_dp_mpeg2_avx512;
        pf->trellis_dp_small_mpeg2 = trellis_dp_list_mpeg2;
#endif
    }
#if HAVE_MPEG2 && ARCH_X86_64
    if( cpu&X264_CPU_AVX512ICL )
    {
        pf->coeff_level_run[DCT_LUMA_8x8] = x264_coeff_level_run64_avx512icl;
        pf->trellis_list_mpeg2 = x264_trellis_list_mpeg2_avx512icl;
        pf->trellis_8x8_mpeg2 = x264_trellis_8x8_mpeg2_avx512icl;
        pf->trellis_8x8_mpeg2_x2 = x264_trellis_8x8_mpeg2_x2_avx512icl;
    }
#endif
#endif // HAVE_MMX

#if HAVE_ALTIVEC
    if( cpu&X264_CPU_ALTIVEC )
    {
        pf->quant_2x2_dc = x264_quant_2x2_dc_altivec;
        pf->quant_4x4_dc = x264_quant_4x4_dc_altivec;
        pf->quant_4x4 = x264_quant_4x4_altivec;
        pf->quant_4x4x4 = x264_quant_4x4x4_altivec;
        pf->quant_8x8 = x264_quant_8x8_altivec;

        pf->dequant_4x4 = x264_dequant_4x4_altivec;
        pf->dequant_8x8 = x264_dequant_8x8_altivec;
    }
#endif

#if HAVE_ARMV6
    if( cpu&X264_CPU_ARMV6 )
    {
        pf->coeff_last4 = x264_coeff_last4_arm;
        pf->coeff_last8 = x264_coeff_last8_arm;
    }
#endif
#if HAVE_ARMV6 || HAVE_AARCH64
    if( cpu&X264_CPU_NEON )
    {
        pf->quant_2x2_dc   = x264_quant_2x2_dc_neon;
        pf->quant_4x4      = x264_quant_4x4_neon;
        pf->quant_4x4_dc   = x264_quant_4x4_dc_neon;
        pf->quant_4x4x4    = x264_quant_4x4x4_neon;
        pf->quant_8x8      = x264_quant_8x8_neon;
        pf->dequant_4x4    = x264_dequant_4x4_neon;
        pf->dequant_4x4_dc = x264_dequant_4x4_dc_neon;
        pf->dequant_8x8    = x264_dequant_8x8_neon;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_neon;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_neon;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_neon;
        pf->denoise_dct = x264_denoise_dct_neon;
        pf->decimate_score15 = x264_decimate_score15_neon;
        pf->decimate_score16 = x264_decimate_score16_neon;
        pf->decimate_score64 = x264_decimate_score64_neon;
#if HAVE_MPEG2 && HAVE_ARMV6
        pf->dequant_mpeg2_inter = x264_dequant_mpeg2_inter_neon;
        pf->dequant_mpeg2_intra = x264_dequant_mpeg2_intra_neon;
#endif
#if HAVE_MPEG2 && HAVE_AARCH64
        pf->trellis_dp_small_mpeg2 = trellis_dp_list_mpeg2;
#endif
    }
#endif
#if HAVE_AARCH64
    if( cpu&X264_CPU_ARMV8 )
    {
        pf->coeff_last4 = x264_coeff_last4_aarch64;
        pf->coeff_last8 = x264_coeff_last8_aarch64;
        pf->coeff_level_run4 = x264_coeff_level_run4_aarch64;
    }
    if( cpu&X264_CPU_NEON )
    {
        pf->coeff_level_run8 = x264_coeff_level_run8_neon;
        pf->coeff_level_run[  DCT_LUMA_AC] = x264_coeff_level_run15_neon;
        pf->coeff_level_run[ DCT_LUMA_4x4] = x264_coeff_level_run16_neon;
    }
#endif

#if HAVE_MSA
    if( cpu&X264_CPU_MSA )
    {
        pf->quant_4x4      = x264_quant_4x4_msa;
        pf->quant_4x4_dc   = x264_quant_4x4_dc_msa;
        pf->quant_4x4x4    = x264_quant_4x4x4_msa;
        pf->quant_8x8      = x264_quant_8x8_msa;
        pf->dequant_4x4    = x264_dequant_4x4_msa;
        pf->dequant_4x4_dc = x264_dequant_4x4_dc_msa;
        pf->dequant_8x8    = x264_dequant_8x8_msa;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_msa;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_msa;
    }
#endif

#if HAVE_LSX
    if( cpu&X264_CPU_LSX )
    {
        pf->quant_4x4      = x264_quant_4x4_lsx;
        pf->quant_4x4x4    = x264_quant_4x4x4_lsx;
        pf->quant_8x8      = x264_quant_8x8_lsx;
        pf->quant_4x4_dc   = x264_quant_4x4_dc_lsx;
        pf->quant_2x2_dc   = x264_quant_2x2_dc_lsx;
        pf->dequant_4x4    = x264_dequant_4x4_lsx;
        pf->dequant_8x8    = x264_dequant_8x8_lsx;
        pf->dequant_4x4_dc = x264_dequant_4x4_dc_lsx;
        pf->decimate_score15 = x264_decimate_score15_lsx;
        pf->decimate_score16 = x264_decimate_score16_lsx;
        pf->decimate_score64 = x264_decimate_score64_lsx;
        pf->coeff_last4              = x264_coeff_last4_lsx;
        pf->coeff_last8              = x264_coeff_last8_lsx;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_lsx;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_lsx;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_lsx;
        pf->coeff_level_run8         = x264_coeff_level_run8_lsx;
        pf->coeff_level_run[ DCT_LUMA_AC] = x264_coeff_level_run15_lsx;
        pf->coeff_level_run[DCT_LUMA_4x4] = x264_coeff_level_run16_lsx;
    }
    if( cpu&X264_CPU_LASX )
    {
        pf->quant_4x4x4    = x264_quant_4x4x4_lasx;
        pf->dequant_4x4    = x264_dequant_4x4_lasx;
        pf->dequant_8x8    = x264_dequant_8x8_lasx;
        pf->dequant_4x4_dc = x264_dequant_4x4_dc_lasx;
        pf->coeff_last[ DCT_LUMA_AC] = x264_coeff_last15_lasx;
        pf->coeff_last[DCT_LUMA_4x4] = x264_coeff_last16_lasx;
        pf->coeff_last[DCT_LUMA_8x8] = x264_coeff_last64_lasx;
        pf->coeff_level_run[ DCT_LUMA_AC] = x264_coeff_level_run15_lasx;
        pf->coeff_level_run[DCT_LUMA_4x4] = x264_coeff_level_run16_lasx;
    }
#endif

#endif // HIGH_BIT_DEPTH
    pf->coeff_last[DCT_LUMA_DC]     = pf->coeff_last[DCT_CHROMAU_DC]  = pf->coeff_last[DCT_CHROMAV_DC] =
    pf->coeff_last[DCT_CHROMAU_4x4] = pf->coeff_last[DCT_CHROMAV_4x4] = pf->coeff_last[DCT_LUMA_4x4];
    pf->coeff_last[DCT_CHROMA_AC]   = pf->coeff_last[DCT_CHROMAU_AC]  =
    pf->coeff_last[DCT_CHROMAV_AC]  = pf->coeff_last[DCT_LUMA_AC];
    pf->coeff_last[DCT_CHROMAU_8x8] = pf->coeff_last[DCT_CHROMAV_8x8] = pf->coeff_last[DCT_LUMA_8x8];

    pf->coeff_level_run[DCT_LUMA_DC]     = pf->coeff_level_run[DCT_CHROMAU_DC]  = pf->coeff_level_run[DCT_CHROMAV_DC] =
    pf->coeff_level_run[DCT_CHROMAU_4x4] = pf->coeff_level_run[DCT_CHROMAV_4x4] = pf->coeff_level_run[DCT_LUMA_4x4];
    pf->coeff_level_run[DCT_CHROMA_AC]   = pf->coeff_level_run[DCT_CHROMAU_AC]  =
    pf->coeff_level_run[DCT_CHROMAV_AC]  = pf->coeff_level_run[DCT_LUMA_AC];
}
