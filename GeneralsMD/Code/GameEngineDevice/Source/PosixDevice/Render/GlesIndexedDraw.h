// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Indexed-draw validation shared by the GLES device and the host tests.
**
** D3D9 gives the driver MinVertexIndex/NumVertices as a hint, but the indices in the index buffer
** are the bytes the draw actually reads.  This file scans those bytes, applies BaseVertexIndex with
** checked signed arithmetic, and can build the CPU fallback list for a driver without
** glDrawElementsBaseVertex.  It never writes the caller's index buffer.
*/
#pragma once
#ifndef GLESINDEXEDDRAW_H
#define GLESINDEXEDDRAW_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <exception>
#include <string>
#include <vector>

namespace GlesIndexedDraw
{
struct IndexScan
{
        bool Valid;
        unsigned MinVertex;
        unsigned MaxVertex;
        unsigned InvalidIndex;
        int64_t InvalidFinalVertex;

        IndexScan() : Valid(false), MinVertex(0), MaxVertex(0), InvalidIndex(0), InvalidFinalVertex(0) {}
};

inline uint32_t Read_Index(const uint8_t *bytes, size_t offset, unsigned indexSize)
{
        uint32_t value = 0;
        if (indexSize == 2) {
                uint16_t shortValue = 0;
                memcpy(&shortValue, bytes + offset, sizeof(shortValue));
                value = shortValue;
        } else {
                memcpy(&value, bytes + offset, sizeof(value));
        }
        return value;
}

/// Scans exactly the indices a draw reads.  `startIndex` is in index elements, not bytes.  Every
/// final vertex is BaseVertexIndex + the unsigned index value; negative or wider-than-32-bit results
/// are refused.  When `rewritten` is not null it receives the final 32-bit index values in the same
/// order, which is the safe fallback for a driver without glDrawElementsBaseVertex.
inline bool Scan_Indices(const uint8_t *bytes, unsigned length, unsigned indexSize, unsigned startIndex,
        unsigned indexCount, int baseVertex, IndexScan &scan, std::string &refusal,
        std::vector<unsigned> *rewritten = NULL)
{
        scan = IndexScan();
        refusal.clear();
        if (indexSize != 2 && indexSize != 4) {
                refusal = "an index buffer with an unsupported element size";
                return false;
        }
        const uint64_t begin = (uint64_t)startIndex * indexSize;
        const uint64_t end = begin + (uint64_t)indexCount * indexSize;
        if (begin > length || end > length || end < begin) {
                char why[128];
                snprintf(why, sizeof(why), "an index range past its buffer (start %u, count %u, length %u)",
                        startIndex, indexCount, length);
                refusal = why;
                return false;
        }
        if (indexCount == 0) {
                if (rewritten != NULL) {
                        rewritten->clear();
                }
                scan.Valid = true;
                return true;
        }
        if (bytes == NULL) {
                refusal = "an index buffer with no CPU shadow";
                return false;
        }
        if (rewritten != NULL) {
                try {
                        rewritten->clear();
                        rewritten->reserve(indexCount);
                } catch (const std::exception &) {
                        refusal = "an index fallback list that cannot be allocated";
                        return false;
                }
        }

        bool haveVertex = false;
        uint64_t minVertex = 0;
        uint64_t maxVertex = 0;
        for (unsigned k = 0; k < indexCount; ++k) {
                const uint32_t raw = Read_Index(bytes, (size_t)(begin + (uint64_t)k * indexSize), indexSize);
                const int64_t finalVertex = (int64_t)baseVertex + (int64_t)raw;
                if (finalVertex < 0 || finalVertex > 0xFFFFFFFFll) {
                        scan.InvalidIndex = raw;
                        scan.InvalidFinalVertex = finalVertex;
                        char why[160];
                        snprintf(why, sizeof(why),
                                "index %u at element %u maps to vertex %lld outside 0..4294967295",
                                raw, startIndex + k, (long long)finalVertex);
                        refusal = why;
                        return false;
                }
                if (!haveVertex) {
                        minVertex = maxVertex = (uint64_t)finalVertex;
                        haveVertex = true;
                } else {
                        if ((uint64_t)finalVertex < minVertex) minVertex = (uint64_t)finalVertex;
                        if ((uint64_t)finalVertex > maxVertex) maxVertex = (uint64_t)finalVertex;
                }
                if (rewritten != NULL) {
                        rewritten->push_back((unsigned)finalVertex);
                }
        }
        scan.MinVertex = (unsigned)minVertex;
        scan.MaxVertex = (unsigned)maxVertex;
        scan.Valid = true;
        return true;
}

/// Adds a signed BaseVertexIndex to an already-reordered index list.  This is the second half of the
/// fallback for a flat-shaded draw, whose primitive order is rewritten before the base is applied.
inline bool Add_Base_Vertex(const std::vector<unsigned> &source, int baseVertex, std::vector<unsigned> &out,
        std::string &refusal)
{
        out.clear();
        refusal.clear();
        try {
                out.reserve(source.size());
        } catch (const std::exception &) {
                refusal = "a base-vertex index list that cannot be allocated";
                return false;
        }
        for (size_t k = 0; k < source.size(); ++k) {
                const int64_t finalVertex = (int64_t)baseVertex + (int64_t)source[k];
                if (finalVertex < 0 || finalVertex > 0xFFFFFFFFll) {
                        char why[160];
                        snprintf(why, sizeof(why),
                                "index %u at element %u maps to vertex %lld outside 0..4294967295",
                                source[k], (unsigned)k, (long long)finalVertex);
                        refusal = why;
                        out.clear();
                        return false;
                }
                out.push_back((unsigned)finalVertex);
        }
        return true;
}

} // namespace GlesIndexedDraw

#endif // GLESINDEXEDDRAW_H
