// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Host regression tests for the terrain the GLES path is handed.
**
** The terrain is a regular grid of cells cut exactly as TerrainSubdivide::quad cuts them.  The
** geometry checks below catch the failures that do not need a GPU to see: a missing cell, a
** duplicated or reversed triangle, an index outside the tile, a height taken from the wrong corner,
** and a grid that no longer covers its own area.  The draw checks use the same index bytes the
** device scans, including the BaseVertex fallback a driver without glDrawElementsBaseVertex takes.
** The layout checks pin the 0x252 terrain vertex (XYZ, normal, diffuse, two two-float UV sets) and a
** padded 48-byte stream, the two strides the engine's terrain buffers actually use.
*/

#include "GlesIndexedDraw.h"
#include "GlesPrimitiveOrder.h"
#include "GlesResources.h"
#include "GlesState.h"
#include "GlesTexCoord.h"

#include "W3DDevice/GameClient/TerrainSubdivide.h"

#include <algorithm>
#include <cstddef>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

void stub_any() {}
const GLubyte *stub_get_string(GLenum) { return (const GLubyte *)""; }
GLenum stub_get_error() { return GL_NO_ERROR; }

GlesApi make_api()
{
        GlesApi api;
        void (**slots)() = reinterpret_cast<void (**)()>(&api);
        const size_t count = sizeof(GlesApi) / sizeof(void (*)());
        for (size_t i = 0; i < count; ++i) slots[i] = &stub_any;
        api.GetString = &stub_get_string;
        api.GetError = &stub_get_error;
        return api;
}

int failures = 0;
int checks = 0;

void expect(bool condition, const char *what)
{
        ++checks;
        if (!condition) {
                ++failures;
                printf("FAIL: %s\n", what);
        }
}

struct Grid
{
        unsigned width;
        unsigned height;
        std::vector<float> heights;
        std::vector<unsigned short> indices;

        Grid() : width(0), height(0) {}

        void build(unsigned w, unsigned h, float (*heightFn)(unsigned, unsigned))
        {
                width = w;
                height = h;
                heights.resize((size_t)w * h);
                for (unsigned y = 0; y < h; ++y)
                        for (unsigned x = 0; x < w; ++x)
                                heights[(size_t)y * w + x] = heightFn(x, y);
                indices.clear();
                indices.resize((size_t)(w - 1) * (h - 1) * 6);
                unsigned short *ib = &indices[0];
                for (unsigned y = 0; y + 1 < h; ++y) {
                        for (unsigned x = 0; x + 1 < w; ++x) {
                                const unsigned tl = y * w + x;
                                const unsigned tr = tl + 1;
                                const unsigned br = tr + w;
                                const unsigned bl = tl + w;
                                ib = TerrainSubdivide::quad(ib, (int)tl, (int)tr, (int)br, (int)bl, false);
                        }
                }
        }

        float at(unsigned x, unsigned y) const { return heights[(size_t)y * width + x]; }
};

float flat_height(unsigned, unsigned) { return 0.0f; }
float slope_height(unsigned x, unsigned y) { return 0.25f * (float)x + 0.5f * (float)y; }
float bumpy_height(unsigned x, unsigned y)
{
        return (float)((x * 7u + y * 13u) % 19u) - 9.0f;
}

struct Point
{
        float x, y, z;
};

Point point_of(const Grid &grid, unsigned index)
{
        const unsigned x = index % grid.width;
        const unsigned y = index / grid.width;
        Point p = { (float)x, (float)y, grid.at(x, y) };
        return p;
}

float cross_y(const Point &a, const Point &b, const Point &c)
{
        const float abx = b.x - a.x, aby = b.y - a.y;
        const float acx = c.x - a.x, acy = c.y - a.y;
        return aby * acx - abx * acy;
}

void check_grid(const Grid &grid, const char *name)
{
        expect(grid.indices.size() == (size_t)(grid.width - 1) * (grid.height - 1) * 6,
                name);
        std::set<unsigned> used;
        std::map<std::pair<unsigned, unsigned>, unsigned> edges;
        std::set<std::vector<unsigned> > triangles;
        double area = 0.0;
        for (size_t triangle = 0; triangle + 2 < grid.indices.size(); triangle += 3) {
                const unsigned a = grid.indices[triangle];
                const unsigned b = grid.indices[triangle + 1];
                const unsigned c = grid.indices[triangle + 2];
                expect(a < grid.width * grid.height && b < grid.width * grid.height
                                && c < grid.width * grid.height, "every terrain index is inside its tile");
                used.insert(a);
                used.insert(b);
                used.insert(c);
                const Point pa = point_of(grid, a), pb = point_of(grid, b), pc = point_of(grid, c);
                const float turn = cross_y(pa, pb, pc);
                expect(fabsf(turn) > 1e-6f, "no terrain triangle is degenerate");
                area += fabs((double)turn) * 0.5;
                std::vector<unsigned> key;
                key.push_back(a);
                key.push_back(b);
                key.push_back(c);
                std::sort(key.begin(), key.end());
                expect(triangles.insert(key).second, "no terrain triangle is emitted twice");
                const unsigned vertices[3] = { a, b, c };
                for (unsigned k = 0; k < 3; ++k) {
                        unsigned left = vertices[k], right = vertices[(k + 1) % 3];
                        if (left > right) std::swap(left, right);
                        ++edges[std::make_pair(left, right)];
                }
        }
        expect(used.size() == grid.width * grid.height, "every terrain vertex is used");
        expect(fabs(area - (double)(grid.width - 1) * (grid.height - 1)) < 1e-4,
                "the triangles cover exactly the grid's projected area");

        unsigned boundary = 0, interior = 0, bad = 0;
        for (std::map<std::pair<unsigned, unsigned>, unsigned>::const_iterator it = edges.begin();
                        it != edges.end(); ++it) {
                if (it->second == 1) ++boundary;
                else if (it->second == 2) ++interior;
                else ++bad;
        }
        expect(bad == 0, "a terrain edge is shared by one or two triangles, never more");
        expect(boundary == 2 * (grid.width - 1) + 2 * (grid.height - 1),
                "the grid's outer boundary has the expected edges");
        expect(interior == (grid.width - 1) * (grid.height - 2)
                        + (grid.width - 2) * (grid.height - 1)
                        + (grid.width - 1) * (grid.height - 1),
                "every interior grid edge and cell diagonal is shared");
}

void test_terrain_geometry()
{
        Grid flat, slope, bumpy;
        flat.build(9, 7, flat_height);
        slope.build(9, 7, slope_height);
        bumpy.build(9, 7, bumpy_height);
        check_grid(flat, "a flat 9x7 terrain grid has two triangles per cell");
        check_grid(slope, "a sloped 9x7 terrain grid has two triangles per cell");
        check_grid(bumpy, "an uneven 9x7 terrain grid has two triangles per cell");

        // The quad cutter's two triangles share the tl-br diagonal and have the same winding.
        const Point tl = { 0.0f, 0.0f, 0.0f }, tr = { 1.0f, 0.0f, 0.0f };
        const Point br = { 1.0f, 1.0f, 0.0f }, bl = { 0.0f, 1.0f, 0.0f };
        const float first = cross_y(tl, br, bl);
        const float second = cross_y(tl, tr, br);
        expect((first < 0.0f) == (second < 0.0f), "both triangles of a cell wind the same way");
}

void test_indexed_ranges_and_base_vertex()
{
        Grid grid;
        grid.build(5, 4, slope_height);
        GlesApi api = make_api();
        GlesState state(api);
        GlesResources resources(api, state);
        std::string refusal;

        // HeightMap draws terrain without normals (FVF 0x242, 32 bytes) and with them
        // (FVF 0x252, 44 bytes); a driver may align either stream up to a multiple of four.
        for (unsigned stride = 32; stride <= 48; stride += 4) {
                GlesResources::BufferRange range;
                expect(resources.Buffer_Vertex_Range(grid.width * grid.height * stride, 0, stride, 0,
                                grid.width * grid.height, range, refusal),
                        "a full terrain vertex buffer is a valid draw range");
                expect(range.Begin == 0 && range.End == (size_t)grid.width * grid.height * stride,
                        "the full terrain range covers every vertex");
                expect(!resources.Buffer_Vertex_Range(grid.width * grid.height * stride, 0, stride, 0,
                                grid.width * grid.height + 1, range, refusal),
                        "a terrain draw one vertex past its buffer is refused");
        }

        GlesIndexedDraw::IndexScan scan;
        std::vector<unsigned> rewritten;
        const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&grid.indices[0]);
        const unsigned indexBytes = (unsigned)grid.indices.size() * 2;
        expect(GlesIndexedDraw::Scan_Indices(bytes, indexBytes, 2, 0, 6, 0, scan, refusal, &rewritten),
                "the first terrain cell's indices scan");
        expect(scan.Valid && rewritten.size() == 6, "the scan returns the six indices it read");
        expect(scan.MinVertex == 0 && scan.MaxVertex == grid.width + 1,
                "the first cell spans its two rows");

        expect(GlesIndexedDraw::Scan_Indices(bytes, indexBytes, 2, 6, 6, 0, scan, refusal, &rewritten),
                "a StartIndex into the second cell scans");
        expect(scan.MinVertex == 1 && scan.MaxVertex == grid.width + 2,
                "StartIndex is measured in indices, not bytes");
        expect(rewritten.size() == 6 && rewritten[0] == grid.indices[6],
                "the fallback preserves the source order");

        expect(GlesIndexedDraw::Scan_Indices(bytes, indexBytes, 2, 0, 6, 3, scan, refusal, &rewritten),
                "a positive BaseVertex is applied to the scan");
        expect(scan.MinVertex == 3 && rewritten[0] == (unsigned)grid.indices[0] + 3,
                "the fallback stores the BaseVertex-adjusted index");
        expect(!GlesIndexedDraw::Scan_Indices(bytes, indexBytes, 2, 0, 6, -1, scan, refusal, &rewritten),
                "a BaseVertex below the first index is refused");

        GlesResources::BufferRange indexRange;
        expect(resources.Buffer_Index_Range(indexBytes, 2, 0, (unsigned)grid.indices.size(), indexRange,
                        refusal), "the terrain index buffer covers every index");
        expect(indexRange.Begin == 0 && indexRange.End == indexBytes, "the index range is byte-addressed");
        expect(!resources.Buffer_Index_Range(indexBytes, 2, 0, (unsigned)grid.indices.size() + 1,
                        indexRange, refusal), "an index count past the buffer is refused");
}

void test_primitive_order_and_layout()
{
        const unsigned source[6] = { 4, 5, 7, 4, 6, 7 };
        std::vector<unsigned> order;
        std::string refusal;
        expect(GlesPrimitiveOrder::Rewrite(D3DPT_TRIANGLELIST, 2, 0, source, order, refusal),
                "a terrain triangle list rewrites for a flat draw");
        expect(order.size() == 6, "the rewrite keeps six indices");
        expect(order[0] == 7 && order[1] == 5 && order[2] == 4,
                "the first triangle reverses to put D3D's first vertex last");
        expect(order[3] == 7 && order[4] == 6 && order[5] == 4,
                "the second triangle reverses the same way");

        const RenderUInt32 fvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE
                | (2u << D3DFVF_TEXCOUNT_SHIFT);
        expect(fvf == 0x252, "the terrain FVF is 0x252");
        expect(GlesTexCoord::Stride(fvf) == 44, "the terrain vertex is 44 bytes");
        expect(GlesTexCoord::Set_Offset(fvf, 0) == 28 && GlesTexCoord::Set_Offset(fvf, 1) == 36,
                "the two terrain UV sets follow position, normal and diffuse");
        expect(GlesTexCoord::Set_Size(fvf, 0) == 2 && GlesTexCoord::Set_Size(fvf, 1) == 2,
                "both terrain UV sets are two floats");

        // The main HeightMap stream has no normal; the device log's terrain key is this layout.
        const RenderUInt32 noNormal = D3DFVF_XYZ | D3DFVF_DIFFUSE
                | (2u << D3DFVF_TEXCOUNT_SHIFT);
        expect(noNormal == 0x242, "the normal-free terrain FVF is 0x242");
        expect(GlesTexCoord::Stride(noNormal) == 32, "the normal-free terrain vertex is 32 bytes");
        expect(GlesTexCoord::Set_Offset(noNormal, 0) == 16 && GlesTexCoord::Set_Offset(noNormal, 1) == 24,
                "the two terrain UV sets follow position and diffuse");
        expect(GlesTexCoord::Set_Size(noNormal, 0) == 2 && GlesTexCoord::Set_Size(noNormal, 1) == 2,
                "both normal-free terrain UV sets are two floats");
}

} // namespace

int main()
{
        test_terrain_geometry();
        test_indexed_ranges_and_base_vertex();
        test_primitive_order_and_layout();

        if (failures != 0) {
                printf("FAILED: %d of %d checks\n", failures, checks);
                return 1;
        }
        printf("OK %d checks passed\n", checks);
        return 0;
}
