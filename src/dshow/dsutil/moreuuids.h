/*
 *  DirectShow subtitle & modern YUV media-type GUIDs for VSFilterMod.
 *  Defined as C++17 inline constexpr GUIDs to avoid initguid.h ordering and
 *  Windows SDK version differences.
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#pragma once

#include <guiddef.h>

namespace vsfm_guid {

inline constexpr GUID MakeFourccGuid(unsigned char a, unsigned char b, unsigned char c, unsigned char d)
{
    return {
        static_cast<unsigned long>(a) | (static_cast<unsigned long>(b) << 8)
            | (static_cast<unsigned long>(c) << 16) | (static_cast<unsigned long>(d) << 24),
        0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}
    };
}

inline constexpr GUID MEDIASUBTYPE_I420 = MakeFourccGuid('I', '4', '2', '0');
inline constexpr GUID MEDIASUBTYPE_NV12 = MakeFourccGuid('N', 'V', '1', '2');
inline constexpr GUID MEDIASUBTYPE_P010 = MakeFourccGuid('P', '0', '1', '0');
inline constexpr GUID MEDIASUBTYPE_P016 = MakeFourccGuid('P', '0', '1', '6');

inline constexpr GUID MEDIATYPE_Subtitle =
    {0xe487eb08, 0x6b26, 0x4be9, {0x9d, 0xd3, 0x99, 0x34, 0x34, 0xd3, 0x13, 0xfd}};
inline constexpr GUID MEDIASUBTYPE_UTF8 =
    {0x87c0b230, 0x03a8, 0x4fdf, {0x80, 0x10, 0xb2, 0x7a, 0x58, 0x48, 0x20, 0x0d}};
inline constexpr GUID MEDIASUBTYPE_SSA =
    {0x3020560f, 0x255a, 0x4ddc, {0x80, 0x6e, 0x6c, 0x5c, 0xc6, 0xdc, 0xd7, 0x0a}};
inline constexpr GUID MEDIASUBTYPE_ASS =
    {0x326444f7, 0x686f, 0x47ff, {0xa4, 0xb2, 0xc8, 0xc9, 0x63, 0x07, 0xb4, 0xc2}};
inline constexpr GUID MEDIASUBTYPE_ASS2 =
    {0x370689e7, 0xb226, 0x4f67, {0x97, 0x8d, 0xf1, 0x0b, 0xc1, 0xa9, 0xc6, 0xae}};
inline constexpr GUID MEDIASUBTYPE_VOBSUB =
    {0xf7239e31, 0x9599, 0x4e43, {0x8d, 0xd5, 0xfb, 0xaf, 0x75, 0xcf, 0x37, 0xf1}};
inline constexpr GUID FORMAT_SubtitleInfo =
    {0xa33d2f7d, 0x96bc, 0x4337, {0xb2, 0x3b, 0xa8, 0xb9, 0xfb, 0xc2, 0x95, 0xe9}};

inline constexpr GUID CLSID_OggSplitter =
    {0xf07e245f, 0x5a1f, 0x4d1e, {0x8b, 0xff, 0xdc, 0x31, 0xd8, 0x4a, 0x55, 0xab}};

} // namespace vsfm_guid

#pragma pack(push, 1)
typedef struct
{
    DWORD dwOffset;
    CHAR IsoLang[4];
    WCHAR TrackName[256];
} SUBTITLEINFO;
#pragma pack(pop)
