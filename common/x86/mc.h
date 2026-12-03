/*****************************************************************************
 * mc.h: x86 motion compensation
 *****************************************************************************
 * Copyright (C) 2003-2025 x264 project
 *
 * Authors: Loren Merritt <lorenm@u.washington.edu>
 *          Laurent Aimar <fenrir@via.ecp.fr>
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

#ifndef X264_X86_MC_H
#define X264_X86_MC_H

#define x264_mc_init_mmx x264_template(mc_init_mmx)
void x264_mc_init_mmx( uint32_t cpu, x264_mc_functions_t *pf );

#if ARCH_X86_64
/* mbtree_propagate_list: the original avx2 wrapper and the strip; list2: both lists of a B row */
#define x264_mbtree_propagate_list_avx2 x264_template(mbtree_propagate_list_avx2)
#define x264_mbtree_propagate_list_strip_avx2 x264_template(mbtree_propagate_list_strip_avx2)
#define x264_mbtree_propagate_list2_strip_avx2 x264_template(mbtree_propagate_list2_strip_avx2)
void x264_mbtree_propagate_list_avx2( x264_t *h, uint16_t *ref_costs, int16_t (*mvs)[2], int16_t *propagate_amount,
                                      uint16_t *lowres_costs, int bipred_weight, int mb_y, int len, int list );
void x264_mbtree_propagate_list_strip_avx2( x264_t *h, uint16_t *ref_costs, int16_t (*mvs)[2], int16_t *propagate_amount,
                                            uint16_t *lowres_costs, int bipred_weight, int mb_y, int len, int list );
void x264_mbtree_propagate_list2_strip_avx2( x264_t *h, uint16_t *ref_costs0, uint16_t *ref_costs1,
                                             int16_t (*mvs0)[2], int16_t (*mvs1)[2], int16_t *propagate_amount,
                                             uint16_t *lowres_costs, int bipred_weight0, int bipred_weight1,
                                             int mb_y, int len );
#endif

#if HAVE_MPEG2
#define x264_mc_chroma_mpeg2_ssse3 x264_template(mc_chroma_mpeg2_ssse3)
void x264_mc_chroma_mpeg2_ssse3( uint8_t *dstu, uint8_t *dstv, intptr_t i_dst_stride, uint8_t *src, intptr_t i_src_stride, int mvx, int mvy, int i_width, int i_height );
#define x264_mc_chroma_mpeg2_avx x264_template(mc_chroma_mpeg2_avx)
void x264_mc_chroma_mpeg2_avx( uint8_t *dstu, uint8_t *dstv, intptr_t i_dst_stride, uint8_t *src, intptr_t i_src_stride, int mvx, int mvy, int i_width, int i_height );
#define x264_mc_chroma_mpeg2_avx2 x264_template(mc_chroma_mpeg2_avx2)
void x264_mc_chroma_mpeg2_avx2( uint8_t *dstu, uint8_t *dstv, intptr_t i_dst_stride, uint8_t *src, intptr_t i_src_stride, int mvx, int mvy, int i_width, int i_height );
#define x264_frame_init_lowres_core_mpeg2_sse2 x264_template(frame_init_lowres_core_mpeg2_sse2)
void x264_frame_init_lowres_core_mpeg2_sse2( uint8_t *src0, uint8_t *dst0, uint8_t *dsth, uint8_t *dstv, uint8_t *dstc, intptr_t src_stride, intptr_t dst_stride, int width, int height );
#define x264_frame_init_lowres_core_mpeg2_ssse3 x264_template(frame_init_lowres_core_mpeg2_ssse3)
void x264_frame_init_lowres_core_mpeg2_ssse3( uint8_t *src0, uint8_t *dst0, uint8_t *dsth, uint8_t *dstv, uint8_t *dstc, intptr_t src_stride, intptr_t dst_stride, int width, int height );
#define x264_frame_init_lowres_core_mpeg2_avx2 x264_template(frame_init_lowres_core_mpeg2_avx2)
void x264_frame_init_lowres_core_mpeg2_avx2( uint8_t *src0, uint8_t *dst0, uint8_t *dsth, uint8_t *dstv, uint8_t *dstc, intptr_t src_stride, intptr_t dst_stride, int width, int height );
#define x264_hpel_filter_mpeg2_sse2 x264_template(hpel_filter_mpeg2_sse2)
void x264_hpel_filter_mpeg2_sse2( uint8_t *dsth, uint8_t *dstv, uint8_t *dstc, uint8_t *src, intptr_t stride, int width, int height, int16_t *buf );
#define x264_hpel_filter_mpeg2_avx x264_template(hpel_filter_mpeg2_avx)
void x264_hpel_filter_mpeg2_avx( uint8_t *dsth, uint8_t *dstv, uint8_t *dstc, uint8_t *src, intptr_t stride, int width, int height, int16_t *buf );
#define x264_hpel_filter_mpeg2_avx2 x264_template(hpel_filter_mpeg2_avx2)
void x264_hpel_filter_mpeg2_avx2( uint8_t *dsth, uint8_t *dstv, uint8_t *dstc, uint8_t *src, intptr_t stride, int width, int height, int16_t *buf );
#endif

#endif
