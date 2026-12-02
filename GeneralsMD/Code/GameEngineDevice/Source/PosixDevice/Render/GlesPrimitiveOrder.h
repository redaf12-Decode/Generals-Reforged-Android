// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** D3D9 flat shading with GLES's provoking-vertex convention.
**
** D3D9 flat shading takes the colour of the first vertex of each primitive.  GLES flat varyings
** take the colour of the last vertex (no core ES 3.x call changes that).  Reversing the vertices
** of every primitive for a flat draw makes the last vertex the one D3D9 calls first; positions and
** attributes are untouched, so the geometry is the same triangle, line or point.  Triangles are
** also winding-reversed, which GlesDevice9 accounts for by flipping the front face for that draw.
**
** The triangle-strip order follows GL's own primitive assembly (and the reference in
** ffreference.cpp): even triangles (t, t+1, t+2), odd triangles (t+1, t, t+2).  A fan's D3D9
** provoking vertex is the first non-spoke vertex, so its rewritten triangle is (0, t+2, t+1).
*/
#pragma once
#ifndef GLESPRIMITIVEORDER_H
#define GLESPRIMITIVEORDER_H

#include "Platform/D3D9Posix.h"

#include <string>
#include <vector>

namespace GlesPrimitiveOrder
{
inline unsigned Vertex_Count(unsigned primitiveType, unsigned primitiveCount, bool &valid)
{
        valid = true;
        switch (primitiveType) {
        case D3DPT_POINTLIST: return primitiveCount;
        case D3DPT_LINELIST: return 2u * primitiveCount;
        case D3DPT_LINESTRIP: return primitiveCount + 1u;
        case D3DPT_TRIANGLELIST: return 3u * primitiveCount;
        case D3DPT_TRIANGLESTRIP:
        case D3DPT_TRIANGLEFAN: return primitiveCount + 2u;
        default: valid = false; return 0;
        }
}

/// 0 points, 1 lines, 2 triangles; -1 for a primitive this backend cannot rewrite.
inline int Draw_Mode(unsigned primitiveType)
{
        switch (primitiveType) {
        case D3DPT_POINTLIST: return 0;
        case D3DPT_LINELIST:
        case D3DPT_LINESTRIP: return 1;
        case D3DPT_TRIANGLELIST:
        case D3DPT_TRIANGLESTRIP:
        case D3DPT_TRIANGLEFAN: return 2;
        default: return -1;
        }
}

inline unsigned Output_Count(unsigned primitiveType, unsigned primitiveCount)
{
        switch (primitiveType) {
        case D3DPT_POINTLIST: return primitiveCount;
        case D3DPT_LINELIST:
        case D3DPT_LINESTRIP: return 2u * primitiveCount;
        case D3DPT_TRIANGLELIST:
        case D3DPT_TRIANGLESTRIP:
        case D3DPT_TRIANGLEFAN: return 3u * primitiveCount;
        default: return 0;
        }
}

/// Rewrites one draw's vertex order.  `sourceIndices` is null for a non-indexed draw; otherwise it is
/// the `Vertex_Count` indices the draw reads, already advanced past StartIndex.  `startVertex` is
/// applied only when `sourceIndices` is null.  Returns false for an unknown primitive type.
inline bool Rewrite(unsigned primitiveType, unsigned primitiveCount, unsigned startVertex,
        const unsigned *sourceIndices, std::vector<unsigned> &order, std::string &refusal)
{
        order.clear();
        const int mode = Draw_Mode(primitiveType);
        if (mode < 0) {
                refusal = "an unknown primitive type for a flat-shaded draw";
                return false;
        }
        const unsigned outputCount = Output_Count(primitiveType, primitiveCount);
        order.reserve(outputCount);
        const auto at = [sourceIndices, startVertex](unsigned vertex) {
                return sourceIndices != NULL ? sourceIndices[vertex] : startVertex + vertex;
        };

        switch (primitiveType) {
        case D3DPT_POINTLIST:
                for (unsigned i = 0; i < primitiveCount; ++i) {
                        order.push_back(at(i));
                }
                break;
        case D3DPT_LINELIST:
                for (unsigned t = 0; t < primitiveCount; ++t) {
                        order.push_back(at(2u * t + 1u));
                        order.push_back(at(2u * t));
                }
                break;
        case D3DPT_LINESTRIP:
                for (unsigned t = 0; t < primitiveCount; ++t) {
                        order.push_back(at(t + 1u));
                        order.push_back(at(t));
                }
                break;
        case D3DPT_TRIANGLELIST:
                for (unsigned t = 0; t < primitiveCount; ++t) {
                        order.push_back(at(3u * t + 2u));
                        order.push_back(at(3u * t + 1u));
                        order.push_back(at(3u * t));
                }
                break;
        case D3DPT_TRIANGLESTRIP:
                for (unsigned t = 0; t < primitiveCount; ++t) {
                        // Reverse GL's assembled winding: even (t, t+1, t+2), odd (t+1, t, t+2).
                        order.push_back(at(t + 2u));
                        if (t & 1u) {
                                order.push_back(at(t));
                                order.push_back(at(t + 1u));
                        } else {
                                order.push_back(at(t + 1u));
                                order.push_back(at(t));
                        }
                }
                break;
        case D3DPT_TRIANGLEFAN:
                for (unsigned t = 0; t < primitiveCount; ++t) {
                        // D3D9 provokes the first non-spoke vertex (t+1), not the spoke itself.
                        order.push_back(at(0));
                        order.push_back(at(t + 2u));
                        order.push_back(at(t + 1u));
                }
                break;
        default:
                refusal = "an unknown primitive type for a flat-shaded draw";
                return false;
        }
        return true;
}

} // namespace GlesPrimitiveOrder

#endif // GLESPRIMITIVEORDER_H
