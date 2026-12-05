/*
**	Copyright 2026 İlyas Akın
**	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Portions adapted from GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/dx11backend.cpp by Olcay Seygan (upstream CnCGeneralsZH-Reforged), GPL-3.0-or-later.

// The draw's resolve (decision 7, phase A3c): the device's D3D9 state, as set, into D3's generator
// descriptions and the constants their programs read.  It reads the state the way dx11backend reads its
// mirror of the same state (Build_Combiner_Description, Build_Vertex_Description, Upload_Constants), so
// the two backends hand the generators the same thing; dx11backend's own additions (normal maps, the
// shadow map) are not A3's.  And D3D9's documented initial states, which the draw is the first to read.

#include "PosixDevice9.h"
#include "Platform/WaterUnderwaterClarity.h"
#include "PosixResources9.h"
#include "SdlConstants.h"
#include "SdlCreationLog.h"

#include "engineshader.h"
#include "ffshader.h"
#include "ffvertex.h"
#include "Platform/WaterFftSampling.h"
#include "Platform/WaterWaveHeading.h"
#include "Platform/WaterPerformanceSettings.h"
#include "Platform/WaterFoamHistory.h"

#include <SDL3/SDL.h>

#include <math.h>
#include <cmath>
#include <set>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void PosixDevice9::Shore_Begin(bool enabled)
{
	Shore_End();
	ShoreActive=enabled;
}
void PosixDevice9::Shore_End()
{
	ShoreActive=ShoreHasPatch=ShoreHasTrack=false;ShoreRegions.clear();
}
void PosixDevice9::Shore_Patch(const WaterShoreOverlay::Quad *patch)
{
	ShoreHasPatch=ShoreActive && patch && WaterShoreOverlay::Convex(*patch);
	if(ShoreHasPatch) ShorePatch=*patch;
}
void PosixDevice9::Shore_Track(const WaterShoreOverlay::Quad *track)
{
	ShoreHasTrack=ShoreActive && track && WaterShoreOverlay::Convex(*track);
	if(ShoreHasTrack) ShoreTrack=*track;
}
void PosixWaterShoreBegin(IDirect3DDevice9 *d,bool e) {if(d) static_cast<PosixDevice9*>(d)->Shore_Begin(e);}
void PosixWaterShoreEnd(IDirect3DDevice9 *d) {if(d) static_cast<PosixDevice9*>(d)->Shore_End();}
void PosixWaterShorePatch(IDirect3DDevice9 *d,const WaterShoreOverlay::Quad *q) {if(d) static_cast<PosixDevice9*>(d)->Shore_Patch(q);}
void PosixWaterShoreTrack(IDirect3DDevice9 *d,const WaterShoreOverlay::Quad *q) {if(d) static_cast<PosixDevice9*>(d)->Shore_Track(q);}

//-------------------------------------------------------------------------------------------------
// D3D9's initial state, from its documentation of each state.  A float state holds its float's bits.
//-------------------------------------------------------------------------------------------------

static RenderUInt32 float_bits(float value)
{
	RenderUInt32 bits;
	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

void PosixDevice9::Set_Default_States()
{
	RenderUInt32 *rs = RenderStates;
	rs[D3DRS_ZENABLE] = Parameters.EnableAutoDepthStencil ? D3DZB_TRUE : D3DZB_FALSE;
	rs[D3DRS_FILLMODE] = D3DFILL_SOLID;
	rs[D3DRS_SHADEMODE] = D3DSHADE_GOURAUD;
	rs[D3DRS_ZWRITEENABLE] = 1;
	rs[D3DRS_ALPHATESTENABLE] = 0;
	rs[D3DRS_LASTPIXEL] = 1;
	rs[D3DRS_SRCBLEND] = D3DBLEND_ONE;
	rs[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
	rs[D3DRS_CULLMODE] = D3DCULL_CCW;
	rs[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
	rs[D3DRS_ALPHAREF] = 0;
	rs[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
	rs[D3DRS_DITHERENABLE] = 0;
	rs[D3DRS_ALPHABLENDENABLE] = 0;
	rs[D3DRS_FOGENABLE] = 0;
	rs[D3DRS_SPECULARENABLE] = 0;
	rs[D3DRS_FOGCOLOR] = 0;
	rs[D3DRS_FOGTABLEMODE] = D3DFOG_NONE;
	rs[D3DRS_FOGSTART] = float_bits(0.0f);
	rs[D3DRS_FOGEND] = float_bits(1.0f);
	rs[D3DRS_FOGDENSITY] = float_bits(1.0f);
	rs[D3DRS_RANGEFOGENABLE] = 0;
	rs[D3DRS_STENCILENABLE] = 0;
	rs[D3DRS_STENCILFAIL] = D3DSTENCILOP_KEEP;
	rs[D3DRS_STENCILZFAIL] = D3DSTENCILOP_KEEP;
	rs[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
	rs[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
	rs[D3DRS_STENCILREF] = 0;
	rs[D3DRS_STENCILMASK] = 0xFFFFFFFFu;
	rs[D3DRS_STENCILWRITEMASK] = 0xFFFFFFFFu;
	rs[D3DRS_TEXTUREFACTOR] = 0xFFFFFFFFu;
	rs[D3DRS_CLIPPING] = 1;
	rs[D3DRS_LIGHTING] = 1;
	rs[D3DRS_AMBIENT] = 0;
	rs[D3DRS_FOGVERTEXMODE] = D3DFOG_NONE;
	rs[D3DRS_COLORVERTEX] = 1;
	rs[D3DRS_LOCALVIEWER] = 1;
	rs[D3DRS_NORMALIZENORMALS] = 0;
	rs[D3DRS_DIFFUSEMATERIALSOURCE] = D3DMCS_COLOR1;
	rs[D3DRS_SPECULARMATERIALSOURCE] = D3DMCS_COLOR2;
	rs[D3DRS_AMBIENTMATERIALSOURCE] = D3DMCS_MATERIAL;
	rs[D3DRS_EMISSIVEMATERIALSOURCE] = D3DMCS_MATERIAL;
	rs[D3DRS_VERTEXBLEND] = D3DVBF_DISABLE;
	rs[D3DRS_CLIPPLANEENABLE] = 0;
	rs[D3DRS_POINTSIZE] = float_bits(1.0f);
	rs[D3DRS_POINTSIZE_MIN] = float_bits(1.0f);
	rs[D3DRS_POINTSPRITEENABLE] = 0;
	rs[D3DRS_POINTSCALEENABLE] = 0;
	rs[D3DRS_MULTISAMPLEANTIALIAS] = 1;
	rs[D3DRS_MULTISAMPLEMASK] = 0xFFFFFFFFu;
	rs[D3DRS_POINTSIZE_MAX] = float_bits(64.0f);
	rs[D3DRS_COLORWRITEENABLE] = 0x0000000Fu;
	rs[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
	rs[D3DRS_SCISSORTESTENABLE] = 0;
	rs[D3DRS_SLOPESCALEDEPTHBIAS] = 0;
	rs[D3DRS_DEPTHBIAS] = 0;
	rs[D3DRS_TWOSIDEDSTENCILMODE] = 0;
	rs[D3DRS_CCW_STENCILFAIL] = D3DSTENCILOP_KEEP;
	rs[D3DRS_CCW_STENCILZFAIL] = D3DSTENCILOP_KEEP;
	rs[D3DRS_CCW_STENCILPASS] = D3DSTENCILOP_KEEP;
	rs[D3DRS_CCW_STENCILFUNC] = D3DCMP_ALWAYS;
	rs[D3DRS_SEPARATEALPHABLENDENABLE] = 0;
	rs[D3DRS_SRCBLENDALPHA] = D3DBLEND_ONE;
	rs[D3DRS_DESTBLENDALPHA] = D3DBLEND_ZERO;
	rs[D3DRS_BLENDOPALPHA] = D3DBLENDOP_ADD;
	rs[D3DRS_BLENDFACTOR] = 0xFFFFFFFFu;

	// Stage 0 modulates the texture with the diffuse colour and takes the texture's alpha; every other
	// stage is disabled.  Each stage reads the coordinate set of its own number.
	for (int stage = 0; stage < TEXTURE_STAGE_COUNT; ++stage) {
		RenderUInt32 *ts = TextureStageStates[stage];
		ts[D3DTSS_COLOROP] = stage == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
		ts[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
		ts[D3DTSS_COLORARG2] = D3DTA_CURRENT;
		ts[D3DTSS_ALPHAOP] = stage == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
		ts[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
		ts[D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
		ts[D3DTSS_TEXCOORDINDEX] = (RenderUInt32)stage;
		ts[D3DTSS_TEXTURETRANSFORMFLAGS] = D3DTTFF_DISABLE;
		ts[D3DTSS_COLORARG0] = D3DTA_CURRENT;
		ts[D3DTSS_ALPHAARG0] = D3DTA_CURRENT;
		ts[D3DTSS_RESULTARG] = D3DTA_CURRENT;
	}
	for (int sampler = 0; sampler < SAMPLER_COUNT; ++sampler) {
		RenderUInt32 *ss = SamplerStates[sampler];
		ss[D3DSAMP_ADDRESSU] = D3DTADDRESS_WRAP;
		ss[D3DSAMP_ADDRESSV] = D3DTADDRESS_WRAP;
		ss[D3DSAMP_ADDRESSW] = D3DTADDRESS_WRAP;
		ss[D3DSAMP_BORDERCOLOR] = 0;
		ss[D3DSAMP_MAGFILTER] = D3DTEXF_POINT;
		ss[D3DSAMP_MINFILTER] = D3DTEXF_POINT;
		ss[D3DSAMP_MIPFILTER] = D3DTEXF_NONE;
		ss[D3DSAMP_MIPMAPLODBIAS] = 0;
		ss[D3DSAMP_MAXMIPLEVEL] = 0;
		ss[D3DSAMP_MAXANISOTROPY] = 1;
	}
}

//-------------------------------------------------------------------------------------------------
// The descriptions.
//-------------------------------------------------------------------------------------------------

bool PosixDevice9::Stage_Ends_Cascade(unsigned int stage) const
{
	// A disabled stage ends it; so does one whose COLORARG1 is the texture when none is bound.  That
	// second case is D3D9's documented one (FFReference's N20, from the D3DTA and texture blending
	// pages); ffshader's own answer for a stage with no texture is opaque white, which D3 left for a
	// Windows measurement to settle, and a stage that reads the texture only elsewhere still gets it.
	const RenderUInt32 *ts = TextureStageStates[stage];
	return ts[D3DTSS_COLOROP] == D3DTOP_DISABLE
		|| ((ts[D3DTSS_COLORARG1] & D3DTA_SELECTMASK) == D3DTA_TEXTURE && Textures[stage] == NULL);
}

void PosixDevice9::Build_Combiner_Description(CombinerDescription &description) const
{
	// memset first, as dx11backend's does: descriptions are compared with memcmp, padding included.
	memset(&description, 0, sizeof(description));

	// The alpha test and the fog are pipeline state under D3D9 and instructions in the program here.
	description.PixelPipeline.AlphaTestEnabled = RenderStates[D3DRS_ALPHATESTENABLE] != 0;
	description.PixelPipeline.AlphaFunction = RenderStates[D3DRS_ALPHAFUNC];
	if (SunActive && RenderStates[D3DRS_ALPHABLENDENABLE]) {
		description.PixelPipeline.AlphaTestEnabled = true;
		const bool addsLight = RenderStates[D3DRS_DESTBLEND] == D3DBLEND_ONE || RenderStates[D3DRS_SRCBLEND] == D3DBLEND_ONE;
		description.PixelPipeline.AlphaFunction = addsLight ? D3DCMP_NEVER : D3DCMP_GREATEREQUAL;
	}
	description.PixelPipeline.FogEnabled = RenderStates[D3DRS_FOGENABLE] != 0;
	description.SpecularAdd = RenderStates[D3DRS_SPECULARENABLE] != 0;
	description.FlatShading = RenderStates[D3DRS_SHADEMODE] == D3DSHADE_FLAT;

	if (Stage_Ends_Cascade(0)) {
		// No texturing: D3D9 draws the diffuse colour and its alpha.  The generator ends its chain at a
		// disabled stage and would refuse, so this is the one-stage combiner that means the same.
		CombinerStage &stage = description.Stages[0];
		stage.ColourOperation = D3DTOP_SELECTARG1;
		stage.ColourArgument1 = D3DTA_DIFFUSE;
		stage.ColourArgument2 = D3DTA_CURRENT;
		stage.ColourArgument0 = D3DTA_CURRENT;
		stage.AlphaOperation = D3DTOP_SELECTARG1;
		stage.AlphaArgument1 = D3DTA_DIFFUSE;
		stage.AlphaArgument2 = D3DTA_CURRENT;
		stage.AlphaArgument0 = D3DTA_CURRENT;
		stage.TextureCoordinateIndex = 0;
		stage.TextureBound = false;
		stage.Constant = 0;
		stage.ResultArgument = D3DTA_CURRENT;
		description.StageCount = 1;
		return;
	}

	for (unsigned index = 0; index < MAXIMUM_COMBINER_STAGES; ++index) {
		const RenderUInt32 *ts = TextureStageStates[index];
		if (Stage_Ends_Cascade(index)) {
			break;
		}
		CombinerStage &stage = description.Stages[index];
		stage.ColourOperation = ts[D3DTSS_COLOROP];
		stage.ColourArgument0 = ts[D3DTSS_COLORARG0];
		stage.ColourArgument1 = ts[D3DTSS_COLORARG1];
		stage.ColourArgument2 = ts[D3DTSS_COLORARG2];
		stage.AlphaOperation = ts[D3DTSS_ALPHAOP];
		stage.AlphaArgument0 = ts[D3DTSS_ALPHAARG0];
		stage.AlphaArgument1 = ts[D3DTSS_ALPHAARG1];
		stage.AlphaArgument2 = ts[D3DTSS_ALPHAARG2];
		stage.TextureCoordinateIndex = ts[D3DTSS_TEXCOORDINDEX];
		stage.TextureBound = Textures[index] != NULL;
		stage.Constant = ts[D3DTSS_CONSTANT];
		stage.ResultArgument = ts[D3DTSS_RESULTARG];
		description.StageCount = index + 1;
	}
}

// A material source as D3D9 reads it: COLOR1 or COLOR2 names the vertex's diffuse or specular colour,
// and with COLORVERTEX off, or a vertex that has not got that colour, the material's own is used
// ("D3DMATERIALCOLORSOURCE").  The generator reads no vertex specular, so COLOR2 it can take only as that
// fallback.
static RenderUInt32 material_source(RenderUInt32 source, RenderUInt32 fvf, bool colour_vertex)
{
	if (source == D3DMCS_COLOR1 && (!colour_vertex || (fvf & D3DFVF_DIFFUSE) == 0)) {
		return D3DMCS_MATERIAL;
	}
	if (source == D3DMCS_COLOR2 && (!colour_vertex || (fvf & D3DFVF_SPECULAR) == 0)) {
		return D3DMCS_MATERIAL;
	}
	return source;
}

bool PosixDevice9::Build_Vertex_Description(VertexPipelineDescription &description, std::string *refusal, bool staticLights) const
{
	memset(&description, 0, sizeof(description));
	description.FVF = FVF;
	// Pretransformed vertices skip transform and lighting altogether.
	description.LightingEnabled = RenderStates[D3DRS_LIGHTING] != 0 && (FVF & D3DFVF_POSITION_MASK) != D3DFVF_XYZRHW;
	description.HemiAmbient = HemiAmbient && !SunActive && description.LightingEnabled;
	description.SpecularEnabled = RenderStates[D3DRS_SPECULARENABLE] != 0;
	description.LocalViewer = RenderStates[D3DRS_LOCALVIEWER] != 0;
	description.FlatShading = RenderStates[D3DRS_SHADEMODE] == D3DSHADE_FLAT;
	description.NormalizeNormals = RenderStates[D3DRS_NORMALIZENORMALS] != 0;
	description.ColourVertexEnabled = RenderStates[D3DRS_COLORVERTEX] != 0;
	const bool colour_vertex = description.ColourVertexEnabled;
	description.DiffuseMaterialSource = material_source(RenderStates[D3DRS_DIFFUSEMATERIALSOURCE], FVF, colour_vertex);
	description.AmbientMaterialSource = material_source(RenderStates[D3DRS_AMBIENTMATERIALSOURCE], FVF, colour_vertex);
	description.EmissiveMaterialSource = material_source(RenderStates[D3DRS_EMISSIVEMATERIALSOURCE], FVF, colour_vertex);
	description.SpecularMaterialSource = material_source(RenderStates[D3DRS_SPECULARMATERIALSOURCE], FVF, colour_vertex);

	// The enabled lights, packed down in order: the program declares them contiguously, and
	// Build_Constants packs their fields the same way.  Unlit, the program has none.
	description.LightCount = 0;
	const bool *enabled = staticLights && Static_Lighting_Matches() ? StaticLightsEnabled : LightsEnabled;
	const D3DLIGHT9 *lights = staticLights && Static_Lighting_Matches() ? StaticLights : Lights;
	for (unsigned index = 0; index < LIGHT_COUNT && description.LightingEnabled; ++index) {
		if (!enabled[index]) {
			continue;
		}
		if (description.LightCount == MAXIMUM_VERTEX_LIGHTS) {
			if (refusal != NULL) *refusal = "more lights enabled than the generator carries";
			return false;
		}
		description.Lights[description.LightCount].Type = lights[index].Type;
		++description.LightCount;
	}

	// The same stages the combiner walk takes: the program only carries coordinates for those.  A
	// disabled stage 0 is the one-stage diffuse combiner, which reads no coordinates but has a stage.
	// With a pixel shader bound the cascade is the program's, and every stage still gets its coordinates
	// from its TEXCOORDINDEX: the engine's programs sample stages whose COLOROP is DISABLE (the terrain's
	// cloud and noise, the water's highlights and shroud), as dx11backend's every_stage has it (A3e-3:
	// without this they sampled at (0, 0), found against the tests' shader interpreter).
	const bool every_stage = PixelShader != NULL;
	description.StageCount = 0;
	for (unsigned index = 0; index < MAXIMUM_VERTEX_STAGES; ++index) {
		if (!every_stage && index > 0 && Stage_Ends_Cascade(index)) {
			break;
		}
		if (!every_stage && index == 0 && Stage_Ends_Cascade(0)) {
			description.StageCount = 1;
			break;
		}
		description.Stages[index].TextureCoordinateIndex = TextureStageStates[index][D3DTSS_TEXCOORDINDEX];
		description.Stages[index].TextureTransformFlags = TextureStageStates[index][D3DTSS_TEXTURETRANSFORMFLAGS];
		description.StageCount = index + 1;
	}

	description.FogEnabled = RenderStates[D3DRS_FOGENABLE] != 0;
	description.FogVertexMode = RenderStates[D3DRS_FOGVERTEXMODE];
	description.RangeFog = RenderStates[D3DRS_RANGEFOGENABLE] != 0;
	// The engine fogs per vertex, LINEAR (dx8wrapper's defaults); the generator has no table fog, and no
	// fog factor taken from the specular alpha, which is D3D9's answer with both modes NONE.
	if (description.FogEnabled && RenderStates[D3DRS_FOGTABLEMODE] != D3DFOG_NONE) {
		if (refusal != NULL) *refusal = "table fog";
		return false;
	}
	if (description.FogEnabled && description.FogVertexMode == D3DFOG_NONE) {
		if (refusal != NULL) *refusal = "fog from the specular alpha (both fog modes NONE)";
		return false;
	}
	return true;
}

//-------------------------------------------------------------------------------------------------
// The constants.  Row major, D3D9's order, which is how the programs declare their matrices.
//-------------------------------------------------------------------------------------------------

static void multiply(const float left[16], const float right[16], float result[16])
{
	for (unsigned row = 0; row < 4; ++row) {
		for (unsigned column = 0; column < 4; ++column) {
			float sum = 0.0f;
			for (unsigned index = 0; index < 4; ++index) {
				sum += left[row * 4 + index] * right[index * 4 + column];
			}
			result[row * 4 + column] = sum;
		}
	}
}

// A light is set in world space and lit in camera space: its position and direction go through the
// view matrix once per light, as the fixed-function pipeline carries them.
static void transform_point(const float source[3], const float matrix[16], float result[4])
{
	for (unsigned column = 0; column < 4; ++column) {
		result[column] = source[0] * matrix[column] + source[1] * matrix[4 + column]
			+ source[2] * matrix[8 + column] + matrix[12 + column];
	}
}

// Visual-only inverse for reconstructing the water surface from depth. Double intermediates keep
// distant camera translations stable; this does not reach simulation or replay arithmetic.
static bool water_inverse(const float source[16], float result[16])
{
	double rows[4][8];
	for (unsigned r = 0; r < 4; ++r)
		for (unsigned c = 0; c < 8; ++c)
			rows[r][c] = c < 4 ? source[r * 4 + c] : (c - 4 == r ? 1.0 : 0.0);
	for (unsigned c = 0; c < 4; ++c) {
		unsigned pivot = c;
		for (unsigned r = c + 1; r < 4; ++r)
			if (fabs(rows[r][c]) > fabs(rows[pivot][c])) pivot = r;
		if (!isfinite(rows[pivot][c]) || fabs(rows[pivot][c]) < 1e-15) return false;
		for (unsigned k = 0; k < 8; ++k) {
			const double saved = rows[c][k]; rows[c][k] = rows[pivot][k]; rows[pivot][k] = saved;
		}
		const double scale = rows[c][c];
		for (unsigned k = 0; k < 8; ++k) rows[c][k] /= scale;
		for (unsigned r = 0; r < 4; ++r) {
			if (r == c) continue;
			const double factor = rows[r][c];
			for (unsigned k = 0; k < 8; ++k) rows[r][k] -= factor * rows[c][k];
		}
	}
	for (unsigned r = 0; r < 4; ++r)
		for (unsigned c = 0; c < 4; ++c) result[r * 4 + c] = (float)rows[r][c + 4];
	return true;
}

static void transform_direction(const float source[3], const float matrix[16], float result[4])
{
	for (unsigned column = 0; column < 4; ++column) {
		result[column] = source[0] * matrix[column] + source[1] * matrix[4 + column] + source[2] * matrix[8 + column];
	}
}

// The inverse transpose of the upper three by three, for the normals: the cofactors over the
// determinant.  A singular matrix gives the identity, as dx11backend's does.
static void inverse_transpose(const float s[16], float result[16])
{
	const float a = s[0], b = s[1], c = s[2];
	const float d = s[4], e = s[5], f = s[6];
	const float g = s[8], h = s[9], i = s[10];
	const float determinant = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
	memset(result, 0, 16 * sizeof(float));
	result[0] = result[5] = result[10] = result[15] = 1.0f;
	if (determinant == 0.0f) {
		return;
	}
	const float scale = 1.0f / determinant;
	result[0] = (e * i - f * h) * scale;
	result[1] = (f * g - d * i) * scale;
	result[2] = (d * h - e * g) * scale;
	result[4] = (c * h - b * i) * scale;
	result[5] = (a * i - c * g) * scale;
	result[6] = (b * g - a * h) * scale;
	result[8] = (b * f - c * e) * scale;
	result[9] = (c * d - a * f) * scale;
	result[10] = (a * e - b * d) * scale;
}

static void colour_of(RenderUInt32 argb, float out[4])
{
	out[0] = (float)((argb >> 16) & 0xFF) / 255.0f;
	out[1] = (float)((argb >> 8) & 0xFF) / 255.0f;
	out[2] = (float)(argb & 0xFF) / 255.0f;
	out[3] = (float)((argb >> 24) & 0xFF) / 255.0f;
}

static void colour_value(const D3DCOLORVALUE &colour, float out[4])
{
	out[0] = colour.r;
	out[1] = colour.g;
	out[2] = colour.b;
	out[3] = colour.a;
}

void PosixDevice9::Build_Constants(SdlVertexConstants &vertex, SdlPixelConstants &pixel, bool staticLights,
        bool buildVertex, bool buildPixel) const
{
	if (buildPixel) {
		Build_Pixel_Constants(pixel);
	}
	if (!buildVertex) {
		return;
	}
	memset(&vertex, 0, sizeof(vertex));

	const float *world = &Transforms[D3DTS_WORLD]._11;
	const float *view = &Transforms[D3DTS_VIEW]._11;
	const float *projection = &Transforms[D3DTS_PROJECTION]._11;
	float world_view[16];
	multiply(world, view, world_view);
	multiply(world_view, projection, vertex.WorldViewProjection);
	memcpy(vertex.WorldView, world_view, sizeof(world_view));
	inverse_transpose(world_view, vertex.NormalTransform);
	for (unsigned stage = 0; stage < MAXIMUM_VERTEX_STAGES; ++stage) {
		memcpy(vertex.TextureMatrix[stage], &Transforms[D3DTS_TEXTURE0 + stage]._11, 16 * sizeof(float));
	}

	colour_value(Material.Ambient, vertex.MaterialAmbient);
	colour_value(Material.Diffuse, vertex.MaterialDiffuse);
	colour_value(Material.Specular, vertex.MaterialSpecular);
	colour_value(Material.Emissive, vertex.MaterialEmissive);
	vertex.MaterialPower[0] = Material.Power;
	// The shared sky/ground blend needs world up expressed in the current camera space.
	if (HemiAmbient && !SunActive) memcpy(vertex.MaterialPower + 1, view + 8, 3 * sizeof(float));
	colour_of(staticLights && Static_Lighting_Matches() ? StaticAmbient : RenderStates[D3DRS_AMBIENT], vertex.GlobalAmbient);

	// Fog start, end and density are floats carried in DWORD states.
	memcpy(&vertex.FogParameters[0], &RenderStates[D3DRS_FOGSTART], sizeof(float));
	memcpy(&vertex.FogParameters[1], &RenderStates[D3DRS_FOGEND], sizeof(float));
	memcpy(&vertex.FogParameters[2], &RenderStates[D3DRS_FOGDENSITY], sizeof(float));
	vertex.ViewportInverse[0] = Viewport.Width != 0 ? 1.0f / (float)Viewport.Width : 0.0f;
	vertex.ViewportInverse[1] = Viewport.Height != 0 ? 1.0f / (float)Viewport.Height : 0.0f;
	// D3D9's XYZRHW positions are absolute screen coordinates; the viewport origin is what turns
	// them into the viewport-relative coordinates the clip-space conversion needs.  The GLES
	// fixed-function generator reads these two components as ViewportInverse.zw; the HLSL/D3D11
	// path ignores them and keeps its viewport-shift convention.
	vertex.ViewportInverse[2] = (float)Viewport.X;
	vertex.ViewportInverse[3] = (float)Viewport.Y;
	vertex.PointSize[0] = *reinterpret_cast<const float *>(&RenderStates[D3DRS_POINTSIZE]);
	vertex.PointSize[1] = *reinterpret_cast<const float *>(&RenderStates[D3DRS_POINTSIZE_MIN]);
	vertex.PointSize[2] = *reinterpret_cast<const float *>(&RenderStates[D3DRS_POINTSIZE_MAX]);

	// The enabled lights in the order Build_Vertex_Description packed them.  The attenuation and the
	// spot cone as DX8Wrapper hands them to the Direct3D 11 backend: {a0, a1, a2, range} and
	// {cos(theta / 2), cos(phi / 2), falloff, 0}.
	const bool *enabled = staticLights && Static_Lighting_Matches() ? StaticLightsEnabled : LightsEnabled;
	const D3DLIGHT9 *lights = staticLights && Static_Lighting_Matches() ? StaticLights : Lights;
	unsigned slot = 0;
	for (unsigned index = 0; index < LIGHT_COUNT && slot < MAXIMUM_VERTEX_LIGHTS; ++index) {
		if (!enabled[index]) {
			continue;
		}
		const D3DLIGHT9 &light = lights[index];
		const float position[3] = { light.Position.x, light.Position.y, light.Position.z };
		const float direction[3] = { light.Direction.x, light.Direction.y, light.Direction.z };
		float (*fields)[4] = vertex.LightFields[slot];
		transform_point(position, view, fields[0]);
		transform_direction(direction, view, fields[1]);
		colour_value(light.Diffuse, fields[2]);
		colour_value(light.Specular, fields[3]);
		fields[4][0] = light.Attenuation0;
		fields[4][1] = light.Attenuation1;
		fields[4][2] = light.Attenuation2;
		fields[4][3] = light.Range;
		fields[5][0] = cosf(light.Theta * 0.5f);
		fields[5][1] = cosf(light.Phi * 0.5f);
		fields[5][2] = light.Falloff;
		fields[5][3] = 0.0f;
		colour_value(light.Ambient, fields[6]);
		++slot;
	}
}

void PosixDevice9::Build_Pixel_Constants(SdlPixelConstants &pixel) const
{
	memset(&pixel, 0, sizeof(pixel));
	colour_of(RenderStates[D3DRS_TEXTUREFACTOR], pixel.TextureFactor);
	colour_of(RenderStates[D3DRS_FOGCOLOR], pixel.FogColour);
	// A whole level, as D3D9 compares it: the program rounds the pixel's alpha to a level first.
	pixel.AlphaReference[0] = SunActive && RenderStates[D3DRS_ALPHABLENDENABLE] ? 8.0f : (float)(RenderStates[D3DRS_ALPHAREF] & 0xFF);
}

bool PosixDevice9::Water_Foam_History_Available() const
{
	// History is an optional CPU-authored image. Never turn a stale stage binding, attachment,
	// invalid mapping or preceding ocean's atlas into a required input of another water draw.
	if (PixelShaderConstants[1][1] > 0.5f || PixelShaderConstants[89][0] <= 0.5f
		|| Textures[14] == NULL || Textures[14]->GetType() != D3DRTYPE_TEXTURE) return false;
	for (unsigned int c = 0; c < 4; ++c)
		if (!std::isfinite(PixelShaderConstants[88][c]) || !std::isfinite(PixelShaderConstants[89][c])) return false;
	if (PixelShaderConstants[88][2] <= 0 || PixelShaderConstants[88][3] <= 0 || PixelShaderConstants[89][2] <= 0) return false;
	const float flags=PixelShaderConstants[89][0];
	if(flags>7 || std::floor(flags)!=flags || (static_cast<unsigned>(flags)&3u)==0u) return false;
	D3DSURFACE_DESC desc;
	if(static_cast<IDirect3DTexture9 *>(Textures[14])->GetLevelDesc(0,&desc)!=D3D_OK
		|| desc.Width==0 || desc.Height==0 || (desc.Usage&D3DUSAGE_RENDERTARGET)!=0) return false;
	// The packed format has two equal logical tiles; malformed/stale bindings must not
	// reinterpret a middle row as a history/direction boundary. Legacy atlases remain valid.
	return (static_cast<unsigned>(flags)&4u)==0u || (desc.Height%2==0
		&& desc.Width<=WaterFoamHistory::MaxAtlasSide && desc.Height<=2*WaterFoamHistory::MaxAtlasSide);
}

void PosixDevice9::Build_Water_Constants(const SdlPixelConstants &pixel_constants, SdlWaterPixelConstants &water) const
{
	memset(&water, 0, sizeof(water));
	water.Combiner = pixel_constants;
	float view_projection[16], inverse_view[16];
	multiply(&Transforms[D3DTS_VIEW]._11, &Transforms[D3DTS_PROJECTION]._11, view_projection);
	if (!water_inverse(view_projection, water.WorldFromClip)
		|| !water_inverse(&Transforms[D3DTS_VIEW]._11, inverse_view)) {
		memset(water.WorldFromClip, 0, sizeof(water.WorldFromClip));
		memset(inverse_view, 0, sizeof(inverse_view));
		for (unsigned i = 0; i < 4; ++i) water.WorldFromClip[i * 5] = inverse_view[i * 5] = 1.0f;
	}
	water.CameraPosition[0] = inverse_view[12];
	water.CameraPosition[1] = inverse_view[13];
	water.CameraPosition[2] = inverse_view[14];
	// Both SV_Position.z and sampled scene depth include the viewport's depth range. Compose its
	// inverse into the unprojection so custom MinZ/MaxZ use the same shader path as the normal range.
	const float depth_range = Viewport.MaxZ - Viewport.MinZ;
	if (depth_range > 1.0e-8f) {
		for (unsigned int column = 0; column < 4; ++column) {
			const float z_row = water.WorldFromClip[8 + column] / depth_range;
			water.WorldFromClip[12 + column] -= Viewport.MinZ * z_row;
			water.WorldFromClip[8 + column] = z_row;
		}
	}
	// Project SSR through the inverse of the exact matrix used for depth reconstruction.
	if (!water_inverse(water.WorldFromClip, water.ClipFromWorld)) {
		memset(water.ClipFromWorld, 0, sizeof(water.ClipFromWorld));
		for (unsigned i = 0; i < 4; ++i) water.ClipFromWorld[i * 5] = 1.0f;
	}
	water.Viewport[0] = (float)Viewport.X + 0.5f;
	water.Viewport[1] = (float)Viewport.Y + 0.5f;
	water.Viewport[2] = (float)Viewport.Width;
	water.Viewport[3] = (float)Viewport.Height;
	memcpy(water.WaterParameters, PixelShaderConstants[1], sizeof(water.WaterParameters));
	memcpy(water.ReflectionArea, PixelShaderConstants[2], sizeof(water.ReflectionArea));
	memcpy(water.SunDirection, PixelShaderConstants[3], sizeof(water.SunDirection));
	memcpy(water.SunColour, PixelShaderConstants[4], sizeof(water.SunColour));
	memcpy(water.TerrainParameters, PixelShaderConstants[5], sizeof(water.TerrainParameters));
	memcpy(water.OpticalParameters, PixelShaderConstants[6], sizeof(water.OpticalParameters));
	memcpy(water.HullParameters, PixelShaderConstants[7], sizeof(water.HullParameters));
	memcpy(water.HullData, PixelShaderConstants[8], sizeof(water.HullData));
	memcpy(water.ContactHullData, PixelShaderConstants[96], sizeof(water.ContactHullData));
	memcpy(water.FoamFillLights, PixelShaderConstants[90], sizeof(water.FoamFillLights));
	memcpy(water.MaterialColor, PixelShaderConstants[ModernWaterMaterial::RegisterColor], sizeof(water.MaterialColor));
	memcpy(water.MaterialParameters, PixelShaderConstants[ModernWaterMaterial::RegisterParameters], sizeof(water.MaterialParameters));
	memcpy(water.MaterialOptics, PixelShaderConstants[WaterUnderwaterClarity::Register], sizeof(water.MaterialOptics));
	memcpy(water.MaterialSurface, PixelShaderConstants[ModernWaterMaterial::RegisterSurface], sizeof(water.MaterialSurface));
	if (Water_Foam_History_Available()) {
		memcpy(water.FoamHistoryArea, PixelShaderConstants[88], sizeof(water.FoamHistoryArea));
		memcpy(water.FoamHistoryParameters, PixelShaderConstants[89], sizeof(water.FoamHistoryParameters));
	}
	// River draws must never inherit a preceding ocean draw's hull field.
	if (water.WaterParameters[1] > 0.5f) water.HullParameters[0] = 0;
}

void PosixDevice9::Build_Water_Visual_Constants(const SdlWaterPixelConstants &water, SdlWaterVisualPixelConstants &visual) const
{
	visual.Water=water;
	memcpy(visual.VisualHullMeta,PixelShaderConstants[WaterHullVisualLayout::MetadataRegister],sizeof(visual.VisualHullMeta));
	// River and empty hull draws must not activate a preceding ocean's packet metadata.
	if(water.HullParameters[0]<=0) memset(visual.VisualHullMeta,0,sizeof(visual.VisualHullMeta));
}

//-------------------------------------------------------------------------------------------------
// The draws (A3c): recorded on the GPU with a window, nothing without one.
//-------------------------------------------------------------------------------------------------

// The vertices a primitive count reads; for an indexed draw, the indices.
static unsigned vertices_of(D3DPRIMITIVETYPE type, unsigned count)
{
	switch (type) {
		case D3DPT_POINTLIST:		return count;
		case D3DPT_LINELIST:		return count * 2;
		case D3DPT_LINESTRIP:		return count + 1;
		case D3DPT_TRIANGLELIST:	return count * 3;
		case D3DPT_TRIANGLESTRIP:	return count + 2;
		case D3DPT_TRIANGLEFAN:		return count + 2;
		default:					return 0;
	}
}

// A fan as a list: triangle k is (0, k + 1, k + 2) of the fan's vertices, D3D9's winding.
template <class Index>
static void expand_fan(const Index *fan, unsigned first, unsigned count, Index *list)
{
	for (unsigned k = 0; k < count; ++k) {
		list[k * 3] = fan != NULL ? fan[0] : (Index)first;
		list[k * 3 + 1] = fan != NULL ? fan[k + 1] : (Index)(first + k + 1);
		list[k * 3 + 2] = fan != NULL ? fan[k + 2] : (Index)(first + k + 2);
	}
}

static bool is_dynamic(IDirect3DVertexBuffer9 *buffer)
{
	D3DVERTEXBUFFER_DESC desc;
	return buffer->GetDesc(&desc) == D3D_OK && (desc.Usage & D3DUSAGE_DYNAMIC) != 0;
}

static bool is_dynamic(IDirect3DIndexBuffer9 *buffer)
{
	D3DINDEXBUFFER_DESC desc;
	return buffer->GetDesc(&desc) == D3D_OK && (desc.Usage & D3DUSAGE_DYNAMIC) != 0;
}

void PosixDevice9::Refuse_Draw(const std::string &reason)
{
	if (SunActive) SunFailed = true;
	unsigned int &count = DrawRefusals[reason];
	if (count++ == 0) {
		fprintf(stderr, "PosixDevice9: a draw refused: %s\n", reason.c_str());
	}
}

// A development aid until A3d's capture: ZH_GPU_TRACE="1024x1024" prints the state of each draw whose
// stage-0 texture is that size, once per distinct program pair and texture, with its first vertices.
void PosixDevice9::Trace_Draw_If_Asked(const DrawCall &call, const std::string &programs,
	PosixVertexBuffer9 *vertex_buffer, unsigned int stride)
{
	static const char *trace = getenv("ZH_GPU_TRACE");
	if (trace == NULL || Textures[0] == NULL || Textures[0]->GetType() != D3DRTYPE_TEXTURE) {
		return;
	}
	if (strcmp(trace, "alphatest") == 0) {
		// Every alpha-tested draw: the trees, the foliage, the cut-out models.
		if (RenderStates[D3DRS_ALPHATESTENABLE] == 0) {
			return;
		}
	}
	else {
		unsigned int width = 0, height = 0;
		if (sscanf(trace, "%ux%u", &width, &height) != 2) {
			return;
		}
		D3DSURFACE_DESC desc;
		static_cast<IDirect3DTexture9 *>(Textures[0])->GetLevelDesc(0, &desc);
		if (desc.Width != width || desc.Height != height) {
			return;
		}
	}
	static std::set<std::string> seen;
	char texture_name[32];
	snprintf(texture_name, sizeof(texture_name), "%p", (void *)Textures[0]);
	if (!seen.insert(programs + " " + texture_name).second || seen.size() > 64) {
		return;
	}
	fprintf(stderr, "TRACE draw: type %u, %u primitives, FVF 0x%x, stride %u, programs %s\n", (unsigned)call.Type,
		call.PrimitiveCount, (unsigned)FVF, stride, programs.c_str());
	for (unsigned int stage = 0; stage < 3; ++stage) {
		const RenderUInt32 *ts = TextureStageStates[stage];
		unsigned int w = 0, h = 0, format = 0;
		if (Textures[stage] != NULL && Textures[stage]->GetType() == D3DRTYPE_TEXTURE) {
			D3DSURFACE_DESC d;
			static_cast<IDirect3DTexture9 *>(Textures[stage])->GetLevelDesc(0, &d);
			w = d.Width; h = d.Height; format = d.Format;
		}
		fprintf(stderr, "TRACE   stage %u: colour op %u (%x,%x,%x) alpha op %u (%x,%x,%x) tci 0x%x ttff %u; texture %ux%u fmt %u;"
			" sampler u%u v%u min%u mag%u mip%u\n", stage, (unsigned)ts[D3DTSS_COLOROP], (unsigned)ts[D3DTSS_COLORARG0],
			(unsigned)ts[D3DTSS_COLORARG1], (unsigned)ts[D3DTSS_COLORARG2], (unsigned)ts[D3DTSS_ALPHAOP],
			(unsigned)ts[D3DTSS_ALPHAARG0], (unsigned)ts[D3DTSS_ALPHAARG1], (unsigned)ts[D3DTSS_ALPHAARG2],
			(unsigned)ts[D3DTSS_TEXCOORDINDEX], (unsigned)ts[D3DTSS_TEXTURETRANSFORMFLAGS], w, h, format,
			(unsigned)SamplerStates[stage][D3DSAMP_ADDRESSU], (unsigned)SamplerStates[stage][D3DSAMP_ADDRESSV],
			(unsigned)SamplerStates[stage][D3DSAMP_MINFILTER], (unsigned)SamplerStates[stage][D3DSAMP_MAGFILTER],
			(unsigned)SamplerStates[stage][D3DSAMP_MIPFILTER]);
	}
	const RenderUInt32 *rs = RenderStates;
	fprintf(stderr, "TRACE   lighting %u colorvertex %u sources d%u a%u e%u s%u; blend %u %u/%u op %u; alphatest %u ref %u func %u;"
		" z %u/%u; cull %u; fog %u; tfactor 0x%08x; ambient 0x%08x; specular %u\n", (unsigned)rs[D3DRS_LIGHTING],
		(unsigned)rs[D3DRS_COLORVERTEX], (unsigned)rs[D3DRS_DIFFUSEMATERIALSOURCE], (unsigned)rs[D3DRS_AMBIENTMATERIALSOURCE],
		(unsigned)rs[D3DRS_EMISSIVEMATERIALSOURCE], (unsigned)rs[D3DRS_SPECULARMATERIALSOURCE], (unsigned)rs[D3DRS_ALPHABLENDENABLE],
		(unsigned)rs[D3DRS_SRCBLEND], (unsigned)rs[D3DRS_DESTBLEND], (unsigned)rs[D3DRS_BLENDOP], (unsigned)rs[D3DRS_ALPHATESTENABLE],
		(unsigned)rs[D3DRS_ALPHAREF], (unsigned)rs[D3DRS_ALPHAFUNC], (unsigned)rs[D3DRS_ZENABLE], (unsigned)rs[D3DRS_ZWRITEENABLE],
		(unsigned)rs[D3DRS_CULLMODE], (unsigned)rs[D3DRS_FOGENABLE], (unsigned)rs[D3DRS_TEXTUREFACTOR], (unsigned)rs[D3DRS_AMBIENT],
		(unsigned)rs[D3DRS_SPECULARENABLE]);
	fprintf(stderr, "TRACE   material diffuse %.2f %.2f %.2f %.2f ambient %.2f %.2f %.2f emissive %.2f %.2f %.2f; lights on:",
		Material.Diffuse.r, Material.Diffuse.g, Material.Diffuse.b, Material.Diffuse.a, Material.Ambient.r, Material.Ambient.g,
		Material.Ambient.b, Material.Emissive.r, Material.Emissive.g, Material.Emissive.b);
	for (unsigned int i = 0; i < LIGHT_COUNT; ++i) {
		if (LightsEnabled[i]) fprintf(stderr, " %u(type %u diffuse %.2f %.2f %.2f)", i, (unsigned)Lights[i].Type,
			Lights[i].Diffuse.r, Lights[i].Diffuse.g, Lights[i].Diffuse.b);
	}
	fprintf(stderr, "\n");
	const uint8_t *bytes = NULL;
	if (call.UserVertices != NULL) {
		bytes = (const uint8_t *)call.UserVertices;
	}
	else if (vertex_buffer != NULL) {
		const unsigned int first = call.Indexed ? (unsigned int)call.BaseVertex + call.MinVertex : call.StartVertex;
		bytes = vertex_buffer->storage().bytes() + StreamOffsets[0] + (size_t)first * stride;
	}
	for (unsigned int v = 0; bytes != NULL && v < 3; ++v) {
		fprintf(stderr, "TRACE   vertex %u:", v);
		for (unsigned int word = 0; word < stride / 4; ++word) {
			uint32_t bits;
			memcpy(&bits, bytes + (size_t)v * stride + word * 4, 4);
			float value;
			memcpy(&value, &bits, 4);
			fprintf(stderr, " %08x(%g)", bits, value);
		}
		fprintf(stderr, "\n");
	}
}


bool PosixDevice9::Engine_Program_Of(const void *shader, const char *stage, int &program)
{
	const std::string name = Engine_Name_Of(shader);
	program = EngineShader_From_File(name.c_str());
	if (program == ENGINE_SHADER_NONE) {
		Refuse_Draw(std::string("a ") + stage + " shader with no transcription: "
			+ (name.empty() ? std::string("one never registered") : name));
		return false;
	}
	return true;
}

RenderResult PosixDevice9::DrawPrimitive(D3DPRIMITIVETYPE type, unsigned int start_vertex, unsigned int primitive_count)
{
	DrawCall call;
	memset(&call, 0, sizeof(call));
	call.Type = type;
	call.PrimitiveCount = primitive_count;
	call.StartVertex = start_vertex;
	return Gpu_Draw(call);
}

RenderResult PosixDevice9::DrawIndexedPrimitive(D3DPRIMITIVETYPE type, int base_vertex, unsigned int min_vertex,
	unsigned int vertex_count, unsigned int start_index, unsigned int primitive_count)
{
	DrawCall call;
	memset(&call, 0, sizeof(call));
	call.Type = type;
	call.PrimitiveCount = primitive_count;
	call.Indexed = true;
	call.BaseVertex = base_vertex;
	call.MinVertex = min_vertex;
	call.VertexCount = vertex_count;
	call.StartIndex = start_index;
	return Gpu_Draw(call);
}

RenderResult PosixDevice9::DrawPrimitiveUP(D3DPRIMITIVETYPE type, unsigned int primitive_count, const void *vertices,
	unsigned int stride)
{
	if (vertices == NULL) {
		Refuse_Draw("a DrawPrimitiveUP with no vertices");
		if (SunActive) SunFailed = true;
		return D3DERR_INVALIDCALL;
	}
	DrawCall call;
	memset(&call, 0, sizeof(call));
	call.Type = type;
	call.PrimitiveCount = primitive_count;
	call.UserVertices = vertices;
	call.UserStride = stride;
	const RenderResult result = Gpu_Draw(call);
	// D3D9: "After calling DrawPrimitiveUP, the stream 0 settings ... are set to NULL."
	Posix_Bind(Streams[0], (IDirect3DVertexBuffer9 *)NULL);
	StreamOffsets[0] = 0;
	StreamStrides[0] = 0;
	return result;
}

#ifdef ZH_RENDERER_GLES_ONLY
RenderResult PosixDevice9::Gpu_Draw(const DrawCall &)
{
	return D3DERR_NOTAVAILABLE;
}
#endif
