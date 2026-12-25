/*
 *  VSFilterMod DirectShow-to-Core C ABI boundary.
 *
 *  Isolates Windows DirectShow/COM headers from src/compat/, which redefines
 *  ATL/MFC/BaseClasses types (CString, CAtl*, CRect, CCritSec, POSITION,
 *  SubPicDesc) globally. Safe to include from both translation-unit worlds.
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct VsfmCoreSub VsfmCoreSub;

typedef enum VsfmCoreKind {
    VSFM_CORE_NONE          = 0,
    VSFM_CORE_TEXT_FILE     = 1,
    VSFM_CORE_TEXT_STREAM   = 2,
    VSFM_CORE_VOBSUB_FILE   = 3,
    VSFM_CORE_VOBSUB_STREAM = 4,
} VsfmCoreKind;

typedef enum VsfmCoreYccMatrix {
    VSFM_YCC_MATRIX_BT601  = 0,
    VSFM_YCC_MATRIX_BT709  = 1,
    VSFM_YCC_MATRIX_BT2020 = 2,
    VSFM_YCC_MATRIX_AUTO   = 3,
} VsfmCoreYccMatrix;

typedef enum VsfmCoreYccRange {
    VSFM_YCC_RANGE_PC   = 0,
    VSFM_YCC_RANGE_TV   = 1,
    VSFM_YCC_RANGE_AUTO = 2,
} VsfmCoreYccRange;

typedef enum VsfmCoreParComp {
    VSFM_PAR_DISABLED      = 0,
    VSFM_PAR_DOWNSCALE     = 1,
    VSFM_PAR_UPSCALE       = 2,
    VSFM_PAR_ACCURATE_SIZE = 3,
} VsfmCoreParComp;

typedef struct VsfmCoreRect {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} VsfmCoreRect;

typedef struct VsfmCoreSubPic {
    int32_t      type;
    int32_t      w;
    int32_t      h;
    int32_t      bpp;
    int32_t      pitch;
    void*        bits;
    VsfmCoreRect vidrect;
} VsfmCoreSubPic;

typedef enum VsfmCorePacketKind {
    VSFM_PKT_UTF8    = 0,
    VSFM_PKT_SSA     = 1,
    VSFM_PKT_ASS2    = 2,
    VSFM_PKT_PLAIN_A = 3,
    VSFM_PKT_GAB1    = 4,
    VSFM_PKT_GAB2    = 5,
    VSFM_PKT_VOBSUB  = 6,
} VsfmCorePacketKind;

VsfmCoreSub* vsfm_core_open_file(const wchar_t* path, int charset);
VsfmCoreSub* vsfm_core_open_text_mem(const void* data, size_t len, int charset,
                                     const wchar_t* name, uint32_t lcid);
VsfmCoreSub* vsfm_core_create_text_stream(const void* header, size_t header_len,
                                          int sver_hint, const wchar_t* name, uint32_t lcid);
VsfmCoreSub* vsfm_core_create_vobsub_stream(const void* idx_header, size_t len,
                                            const wchar_t* name, uint32_t lcid);
void vsfm_core_destroy(VsfmCoreSub* sub);

VsfmCoreKind vsfm_core_kind(const VsfmCoreSub* sub);
int vsfm_core_reload(VsfmCoreSub* sub);

int vsfm_core_add_attached_image(VsfmCoreSub* sub, const wchar_t* name,
                                 const uint8_t* data, size_t len);
int vsfm_core_add_memory_font(const uint8_t* data, size_t len);

int vsfm_core_push_packet(VsfmCoreSub* sub, VsfmCorePacketKind kind,
                          int64_t rt_start, int64_t rt_stop,
                          const uint8_t* data, size_t len);
void vsfm_core_clear_stream(VsfmCoreSub* sub);

int vsfm_core_get_stream_count(const VsfmCoreSub* sub);
int vsfm_core_get_stream(const VsfmCoreSub* sub);
int vsfm_core_set_stream(VsfmCoreSub* sub, int index);
int vsfm_core_get_stream_info(const VsfmCoreSub* sub, int index,
                              wchar_t* buf, size_t buf_chars, uint32_t* out_lcid);

void vsfm_core_set_vobsub_forced(VsfmCoreSub* sub, int only_forced);
void vsfm_core_set_vobsub_alignment(VsfmCoreSub* sub, int override_align,
                                    int x_perc, int y_perc, int hor, int ver);
void vsfm_core_set_text_placement(VsfmCoreSub* sub, int override_placement,
                                  int x_perc, int y_perc);
void vsfm_core_set_par_compensation(VsfmCoreSub* sub, VsfmCoreParComp mode, double par);
void vsfm_core_get_ycbcr(const VsfmCoreSub* sub, VsfmCoreYccMatrix* out_matrix,
                         VsfmCoreYccRange* out_range);

typedef uintptr_t VsfmCorePos;

void        vsfm_core_lock(VsfmCoreSub* sub);
void        vsfm_core_unlock(VsfmCoreSub* sub);
VsfmCorePos vsfm_core_get_start_pos(VsfmCoreSub* sub, int64_t rt, double fps);
VsfmCorePos vsfm_core_get_next_pos(VsfmCoreSub* sub, VsfmCorePos pos);
int64_t     vsfm_core_get_start(VsfmCoreSub* sub, VsfmCorePos pos, double fps);
int64_t     vsfm_core_get_stop(VsfmCoreSub* sub, VsfmCorePos pos, double fps);
int         vsfm_core_is_animated(VsfmCoreSub* sub, VsfmCorePos pos);
int         vsfm_core_render(VsfmCoreSub* sub, const VsfmCoreSubPic* pic,
                             int64_t rt, double fps, VsfmCoreRect* out_bbox);

#ifdef __cplusplus
}
#endif
