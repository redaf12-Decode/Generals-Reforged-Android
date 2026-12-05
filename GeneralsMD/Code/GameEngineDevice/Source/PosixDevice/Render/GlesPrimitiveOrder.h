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

#include "GlesApi.h"
#include "Platform/D3D9Posix.h"

#include <exception>
#include <limits>
#include <string>
#include <vector>

namespace GlesPrimitiveOrder
{
inline bool Multiply_Unsigned(unsigned left, unsigned right, unsigned &result)
{
        if (left != 0 && right > std::numeric_limits<unsigned>::max() / left) {
                return false;
        }
        result = left * right;
        return true;
}

inline bool Add_Unsigned(unsigned left, unsigned right, unsigned &result)
{
        if (right > std::numeric_limits<unsigned>::max() - left) {
                return false;
        }
        result = left + right;
        return true;
}

inline unsigned Vertex_Count(unsigned primitiveType, unsigned primitiveCount, bool &valid)
{
        valid = true;
        unsigned count = 0;
        switch (primitiveType) {
        case D3DPT_POINTLIST:
                count = primitiveCount;
                break;
        case D3DPT_LINELIST:
                if (!Multiply_Unsigned(primitiveCount, 2u, count)) {
                        valid = false;
                        return 0;
                }
                break;
        case D3DPT_LINESTRIP:
                if (!Add_Unsigned(primitiveCount, 1u, count)) {
                        valid = false;
                        return 0;
                }
                break;
        case D3DPT_TRIANGLELIST:
                if (!Multiply_Unsigned(primitiveCount, 3u, count)) {
                        valid = false;
                        return 0;
                }
                break;
        case D3DPT_TRIANGLESTRIP:
        case D3DPT_TRIANGLEFAN:
                if (!Add_Unsigned(primitiveCount, 2u, count)) {
                        valid = false;
                        return 0;
                }
                break;
        default:
                valid = false;
                return 0;
        }
        return count;
}

/// The GLES primitive for a D3D9 primitive type.  False for a type GLES has no equivalent
/// for, rather than silently drawing it as a triangle.
inline bool GL_Mode(unsigned primitiveType, GLenum &mode)
{
        switch (primitiveType) {
        case D3DPT_POINTLIST: mode = GL_POINTS; return true;
        case D3DPT_LINELIST: mode = GL_LINES; return true;
        case D3DPT_LINESTRIP: mode = GL_LINE_STRIP; return true;
        case D3DPT_TRIANGLELIST: mode = GL_TRIANGLES; return true;
        case D3DPT_TRIANGLESTRIP: mode = GL_TRIANGLE_STRIP; return true;
        case D3DPT_TRIANGLEFAN: mode = GL_TRIANGLE_FAN; return true;
        default: return false;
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

inline bool Output_Count_Checked(unsigned primitiveType, unsigned primitiveCount, unsigned &count,
        std::string &refusal)
{
        switch (primitiveType) {
        case D3DPT_POINTLIST:
                count = primitiveCount;
                return true;
        case D3DPT_LINELIST:
        case D3DPT_LINESTRIP:
                if (!Multiply_Unsigned(primitiveCount, 2u, count)) {
                        refusal = "a line primitive count overflows its index count";
                        return false;
                }
                return true;
        case D3DPT_TRIANGLELIST:
        case D3DPT_TRIANGLESTRIP:
        case D3DPT_TRIANGLEFAN:
                if (!Multiply_Unsigned(primitiveCount, 3u, count)) {
                        refusal = "a triangle primitive count overflows its index count";
                        return false;
                }
                return true;
        default:
                refusal = "an unknown primitive type for a flat-shaded draw";
                return false;
        }
}

inline unsigned Output_Count(unsigned primitiveType, unsigned primitiveCount)
{
        unsigned count = 0;
        std::string ignored;
        return Output_Count_Checked(primitiveType, primitiveCount, count, ignored) ? count : 0;
}

/// Rewrites one draw's vertex order.  `sourceIndices` is null for a non-indexed draw; otherwise it is
/// the `Vertex_Count` indices the draw reads, already advanced past StartIndex.  `startVertex` is
/// applied only when `sourceIndices` is null.  Returns false for an unknown primitive type.
inline bool Rewrite(unsigned primitiveType, unsigned primitiveCount, unsigned startVertex,
        const unsigned *sourceIndices, std::vector<unsigned> &order, std::string &refusal)
{
        order.clear();
        refusal.clear();
        const int mode = Draw_Mode(primitiveType);
        if (mode < 0) {
                refusal = "an unknown primitive type for a flat-shaded draw";
                return false;
        }
        unsigned outputCount = 0;
        if (!Output_Count_Checked(primitiveType, primitiveCount, outputCount, refusal)) {
                return false;
        }
        bool vertexCountValid = false;
        const unsigned vertexCount = Vertex_Count(primitiveType, primitiveCount, vertexCountValid);
        if (!vertexCountValid) {
                refusal = "a primitive count overflows its vertex count";
                return false;
        }
        if (sourceIndices == NULL && vertexCount != 0
                && startVertex > std::numeric_limits<unsigned>::max() - (vertexCount - 1u)) {
                refusal = "a flat-shaded start vertex overflows the vertex index";
                return false;
        }
        try {
                order.reserve(outputCount);
        } catch (const std::exception &) {
                refusal = "a flat-shaded index list that cannot be allocated";
                return false;
        }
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
