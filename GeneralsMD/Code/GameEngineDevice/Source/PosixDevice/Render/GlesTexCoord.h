// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The D3D9 texture-coordinate rules the fixed-function vertex generator implements.
**
** They are pure functions of the states the engine sets, with no GL in sight, so a host test can pin
** every mode and every coordinate width without a device, and the generator and the test cannot drift
** apart: the generator calls these, it does not restate them.
**
** D3DTSS_TEXCOORDINDEX carries the generation mode in its high half and the coordinate set in its low
** half.  D3DTSS_TEXTURETRANSFORMFLAGS names how many components of the coordinate the texture matrix
** consumes (D3DTTFF_COUNT1..4) and whether the result is divided by its third component.
**
** The padding matters more than it looks.  D3D9 hands a two-component set to the texture matrix as
** (u, v, 1, 0), so the matrix's third column is the one that translates it - which is where WW3D's
** scrolling mappers put their scroll (mapper.cpp, LinearOffsetTextureMapperClass: "According to the
** docs this should work since its 2D").  Read as (u, v, 0, 1) the scroll is multiplied by zero and
** every scrolling texture stands still; that was a device-visible bug in this backend, and the same
** one in the reference port (its "tank treads did not move" fix, Issue #65).  A three-component
** coordinate - the vertex's own, or one of the generated ones - is padded (x, y, z, 1) instead, which
** is what the environment mappers' +0.5 bias and the water's clip-space matrix are written for.
*/

#pragma once
#ifndef GLESTEXCOORD_H
#define GLESTEXCOORD_H

#include "Platform/D3D9Posix.h"
#include "Platform/RenderTypes.h"

namespace GlesTexCoord
{

/// How a stage's coordinate is obtained, from the high half of D3DTSS_TEXCOORDINDEX.
enum Mode
{
        PASSTHROUGH,            ///< the vertex's own coordinate set
        CAMERA_POSITION,        ///< the position in camera space (terrain shroud, screen-space overlays)
        CAMERA_NORMAL,          ///< the normal in camera space (environment maps)
        CAMERA_REFLECTION,      ///< the reflection vector in camera space (environment maps)
        UNSUPPORTED             ///< a mode D3D9 defines and this backend does not implement
};

inline Mode Mode_Of(RenderUInt32 coordinateIndex)
{
        switch (coordinateIndex & 0xFFFF0000u) {
        case D3DTSS_TCI_PASSTHRU: return PASSTHROUGH;
        case D3DTSS_TCI_CAMERASPACEPOSITION: return CAMERA_POSITION;
        case D3DTSS_TCI_CAMERASPACENORMAL: return CAMERA_NORMAL;
        case D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR: return CAMERA_REFLECTION;
        default: return UNSUPPORTED;
        }
}

/// The coordinate set a stage reads, from the low half of D3DTSS_TEXCOORDINDEX.
inline unsigned Set_Of(RenderUInt32 coordinateIndex) { return coordinateIndex & 0xFFFFu; }

/// D3DTTFF_COUNT1..4, or 0 for D3DTTFF_DISABLE (no matrix).
inline unsigned Count_Of(RenderUInt32 transformFlags) { return transformFlags & 0x0Fu; }

inline bool Projected(RenderUInt32 transformFlags) { return (transformFlags & D3DTTFF_PROJECTED) != 0; }

/// Why a position format is not carried, or NULL when it is D3DFVF_XYZ or D3DFVF_XYZRHW.  The
/// generator and the vertex layout both read this, so their refusals name the same missing feature.
inline const char *Position_Refusal(RenderUInt32 fvf)
{
        switch (fvf & D3DFVF_POSITION_MASK) {
        case D3DFVF_XYZ:
        case D3DFVF_XYZRHW:
                return NULL;
        case D3DFVF_XYZB1:
                return "a blend-weighted position (D3DFVF_XYZB1)";
        case D3DFVF_XYZB2:
                return "a blend-weighted position (D3DFVF_XYZB2)";
        case D3DFVF_XYZB3:
                return "a blend-weighted position (D3DFVF_XYZB3)";
        case D3DFVF_XYZB4:
                return "a blend-weighted position (D3DFVF_XYZB4)";
        case D3DFVF_XYZB5:
                return "a blend-weighted position (D3DFVF_XYZB5)";
        case D3DFVF_XYZW:
                return "an explicit-w position (D3DFVF_XYZW)";
        default:
                return "a position format other than D3DFVF_XYZ or D3DFVF_XYZRHW";
        }
}

/// Why a texture-transform flag word is not carried, or NULL when it is.  D3DTTFF names a count of
/// one to four components, optionally with D3DTTFF_PROJECTED; any other bit or count is a refusal
/// rather than a silently ignored transform.
inline const char *Transform_Refusal(RenderUInt32 transformFlags)
{
        if ((transformFlags & ~0x10Fu) != 0) {
                return "a texture-transform flag other than COUNT1..4 or PROJECTED";
        }
        if ((transformFlags & 0x0Fu) > 4) {
                return "a texture-transform count other than 1..4";
        }
        if ((transformFlags & D3DTTFF_PROJECTED) != 0 && (transformFlags & 0x0Fu) == 0) {
                return "a projected texture transform with no count";
        }
        return NULL;
}

/// How many coordinate sets an FVF carries.
inline unsigned Set_Count(RenderUInt32 fvf)
{
        return (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
}

/// How many floats a set's coordinate has: 1, 2, 3 or 4, and 0 when the format has no such set.
inline unsigned Set_Size(RenderUInt32 fvf, unsigned set)
{
        if (set >= Set_Count(fvf)) {
                return 0;
        }
        // The FVF packs the width as two bits: 0 means two floats, 1 three, 2 four and 3 one.
        static const unsigned SIZE_OF_BITS[4] = { 2, 3, 4, 1 };
        return SIZE_OF_BITS[(fvf >> (16 + set * 2)) & 3];
}

/// How many bytes the attributes before the first texture-coordinate set take: the position, the
/// normal, the point size and the two colours.  Zero for a blend-weighted position, which the layout
/// refuses before it reads an offset.
inline unsigned Set_Base(RenderUInt32 fvf)
{
        unsigned bytes = 0;
        switch (fvf & D3DFVF_POSITION_MASK) {
        case D3DFVF_XYZ: bytes = 12; break;
        case D3DFVF_XYZRHW: bytes = 16; break;
        default: return 0;
        }
        if ((fvf & D3DFVF_NORMAL) != 0) bytes += 12;
        if ((fvf & D3DFVF_PSIZE) != 0) bytes += 4;
        if ((fvf & D3DFVF_DIFFUSE) != 0) bytes += 4;
        if ((fvf & D3DFVF_SPECULAR) != 0) bytes += 4;
        return bytes;
}

/// Where a set's first float sits in the vertex: the byte offset the attribute is declared at.  The
/// widths are the FVF's own, so a two-float set after a four-float one starts four floats later.
inline unsigned Set_Offset(RenderUInt32 fvf, unsigned set)
{
        unsigned offset = Set_Base(fvf);
        for (unsigned index = 0; index < set; ++index) {
                offset += Set_Size(fvf, index) * 4;
        }
        return offset;
}

/// The stride the vertex format adds up to.
inline unsigned Stride(RenderUInt32 fvf)
{
        return Set_Offset(fvf, Set_Count(fvf));
}

/// The GLSL type a vertex attribute of that width is declared as.
inline const char *Type_Name(unsigned size)
{
        switch (size) {
        case 1: return "float";
        case 3: return "vec3";
        case 4: return "vec4";
        default: return "vec2";
        }
}

/// The components of a coordinate the texture matrix consumes: the count, capped by what the vertex has.
inline unsigned Used(unsigned count, unsigned available)
{
        if (count == 0 || count > available) {
                return available;
        }
        return count;
}

/// The (w, q) tail D3D9 pads a coordinate of `used` components with.  The slot after the last used one
/// holds a 1, so a two-component set reaches the matrix as (u, v, 1, 0) and a three-component one as
/// (x, y, z, 1).
inline const char *Tail(unsigned used)
{
        switch (used) {
        case 1: return ", 1.0, 0.0, 0.0";
        case 2: return ", 1.0, 0.0";
        case 3: return ", 1.0";
        default: return "";
        }
}

/// The swizzle that takes the first `used` components of an attribute of width `size`.
inline const char *Swizzle(unsigned used, unsigned size)
{
        if (used >= size) {
                return "";
        }
        switch (used) {
        case 1: return ".x";
        case 2: return ".xy";
        case 3: return ".xyz";
        default: return "";
        }
}

} // namespace GlesTexCoord

#endif // GLESTEXCOORD_H
