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

// Helpers shared with the neutral draw code.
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

#include "SdlSceneContext.h"
#include "SdlGpuFrame.h"
#include "SdlPipelineCache.h"
#include "SdlProgramCache.h"
#include "SdlResourceMirror.h"
SDL_GPUTexture *PosixDevice9::Gpu_Texture_Of(IDirect3DSurface9 *surface, std::string &refusal)
{
	if (surface == BackBuffer) {
		return Gpu->Back_Buffer();
	}
	// A level of a render-target texture draws into that texture's GPU copy, which its draws then sample.
	IDirect3DTexture9 *texture = NULL;
	if (surface->GetContainer(IID_IDirect3DTexture9, (void **)&texture) == D3D_OK && texture != NULL) {
		IDirect3DSurface9 *level0 = NULL;
		texture->GetSurfaceLevel(0, &level0);
		const bool first_level = level0 == surface;
		if (level0 != NULL) {
			level0->Release();
		}
		SDL_GPUTexture *result = NULL;
		if (first_level) {
			result = Mirrors->Texture(texture, refusal);
		}
		else {
			refusal = "a texture level other than the first as a render target";
		}
		texture->Release();
		return result;
	}
	return Mirrors->Surface(surface, false, refusal);
}

bool PosixDevice9::Resolve_Target(SdlTarget &target, std::string &refusal)
{
	if (Sun_Target(target)) return true;
	if (RenderTargets[1] != NULL || RenderTargets[2] != NULL || RenderTargets[3] != NULL) {
		refusal = "more than one render target";
		return false;
	}
	IDirect3DSurface9 *colour = RenderTargets[0];
	if (colour == NULL) {
		refusal = "no render target";
		return false;
	}
	if (Post_Target(colour, target)) {
		// Explicit main and default-filter stand-ins share the prepared scene.
	}
	else if (colour == BackBuffer) {
		target = Gpu->Back_Buffer_Target();
	}
	else {
		D3DSURFACE_DESC desc;
		colour->GetDesc(&desc);
		target.Colour = Gpu_Texture_Of(colour, refusal);
		target.Width = desc.Width;
		target.Height = desc.Height;
		if (target.Colour == NULL) {
			return false;
		}
		target.Depth = NULL;
	}
	// The depth-stencil: the implicit one where it fits, a size-matched scratch one where it does not
	// (D3D9 lets a smaller target borrow the bigger surface; SDL3 GPU wants one size a pass), and a
	// created depth surface's own.  With none bound, the draw's depth state is off and any one serves.
	if (DepthStencil != NULL && DepthStencil != DepthSurface) {
		D3DSURFACE_DESC desc;
		DepthStencil->GetDesc(&desc);
		if (desc.Width == target.Width && desc.Height == target.Height) {
			target.Depth = Mirrors->Surface(DepthStencil, true, refusal);
			return target.Depth != NULL;
		}
	}
	target.Depth = Gpu->Depth_For(target.Width, target.Height);
	if (target.Depth == NULL) {
		refusal = "no depth-stencil of the target's size";
		return false;
	}
	return true;
}

RenderResult PosixDevice9::Gpu_Draw(const DrawCall &call)
{
	// PERF1: the CPU time spent here, added to the frame's when ZH_GPU_TIMING asks.
	struct DrawTimer
	{
		double *Into;
		Uint64 Start;
		explicit DrawTimer(double *into) : Into(into), Start(into != NULL ? SDL_GetTicksNS() : 0) {}
		~DrawTimer() { if (Into != NULL) *Into += (double)(SDL_GetTicksNS() - Start) / 1.0e6; }
	} timer(Timing_Is_Asked() ? &TimingDrawMs : NULL);
	// PERF1's hitch hunt: with ZH_GPU_CREATION_LOG, a draw over 20 ms says how long each of its phases took.
	struct PhaseClock
	{
		bool On;
		double Start, Last;
		double Took[8];
		const char *Names[8];
		int Count;
		double Parts[3];	// inside the copies: textures, samplers, buffers
		int Rounds;
		explicit PhaseClock(bool on) : On(on), Start(on ? Sdl_Now_Ms() : 0.0), Last(Start), Count(0), Rounds(0) { Parts[0] = Parts[1] = Parts[2] = 0.0; }
		double Now() const { return On ? Sdl_Now_Ms() : 0.0; }
		void Part(int which, double since) { if (On) Parts[which] += Sdl_Now_Ms() - since; }
		void Mark(const char *name)
		{
			if (!On || Count == 8) return;
			const double now = Sdl_Now_Ms();
			Names[Count] = name;
			Took[Count++] = now - Last;
			Last = now;
		}
		~PhaseClock()
		{
			const double now = Sdl_Now_Ms();
			if (!On || now - Start <= 20.0) return;
			char line[512];
			int used = snprintf(line, sizeof(line), "PosixDevice9 create: t %10.1f ms  SLOW DRAW %8.2f ms:", Start, now - Start);
			for (int i = 0; i < Count && used > 0 && (size_t)used < sizeof(line); ++i) {
				used += snprintf(line + used, sizeof(line) - used, " %s %.2f", Names[i], Took[i]);
			}
			if (used > 0 && (size_t)used < sizeof(line)) {
				snprintf(line + used, sizeof(line) - used, " rest %.2f (copies: textures %.2f samplers %.2f buffers %.2f rounds %d)",
					now - Last, Parts[0], Parts[1], Parts[2], Rounds);
			}
			Sdl_Creation_Log_Line(line);
		}
	} phases(Sdl_Creation_Log_Asked());

	const unsigned int reads = vertices_of(call.Type, call.PrimitiveCount);
	if (reads == 0 && call.PrimitiveCount != 0) {
		if (SunActive) SunFailed = true;
		return D3DERR_INVALIDCALL;
	}
	if (Gpu == NULL || call.PrimitiveCount == 0) {
		return D3D_OK;		// -headless: drawn into a window nobody sees
	}

	// The engine's own programs (A3e).  The device never runs D3D bytecode: a bound shader is drawn from
	// D3's transcription of the program it was registered as (Platform/EngineShaderName.h), the other half
	// from the generators, as the Direct3D 11 backend draws them.  A shader that cannot be named is refused
	// by its name, never drawn as something close.
	int vertex_engine = ENGINE_SHADER_NONE;
	int pixel_engine = ENGINE_SHADER_NONE;
	if (VertexShader != NULL && !Engine_Program_Of(VertexShader, "vertex", vertex_engine)) {
		return D3D_OK;
	}
	if (PixelShader != NULL && !Engine_Program_Of(PixelShader, "pixel", pixel_engine)) {
		return D3D_OK;
	}
	if (vertex_engine != ENGINE_SHADER_NONE && pixel_engine != ENGINE_SHADER_NONE) {
		Refuse_Draw("an engine vertex program with an engine pixel program (a pair the game does not make)");
		return D3D_OK;
	}
	// The stream's layout is the FVF's with a transcribed program too: D3's Trees reads the tree buffer's
	// FVF slots, as the Direct3D 11 backend lays it out, and its D3D8 declaration only made the shader.
	if (FVF == 0) {
		Refuse_Draw("a vertex declaration and no FVF");
		return D3D_OK;
	}
	if (RenderStates[D3DRS_CLIPPLANEENABLE] != 0) {
		Refuse_Draw("user clip planes");
		return D3D_OK;
	}

	Mirrors->Collect_Dead();
	if (Gpu->Batch_Is_Full()) {
		if (!Gpu->Flush()) { Refuse_Draw("batch submission failed"); return D3D_OK; }
	}
	phases.Mark("dead+full");

	// Where it draws (A3d): the back buffer, or a render target's GPU texture.
	std::string target_refusal;
	SdlTarget target;
	if (!Resolve_Target(target, target_refusal)) {
		Refuse_Draw("the render target: " + target_refusal);
		return D3D_OK;
	}

	const bool foam_requested = EngineShader_Reads_Scene_Depth(static_cast<EngineShaderProgram>(pixel_engine));
	const int foam_plain = pixel_engine == ENGINE_SHADER_WATER_TRAPEZOID_FOAM ?
		ENGINE_SHADER_WATER_CLASSIC_TRAPEZOID : ENGINE_SHADER_WATER_CLASSIC_RIVER;
	bool classic_foam = false, foam_fallback = false;
	SDL_GPUTexture *foam_depth = nullptr, *foam_white = nullptr; SDL_GPUSampler *foam_sampler = nullptr;
	const unsigned foam_fault = foam_requested ? FoamRefusalForTest & 14u : 0;
	if (foam_requested) {
		FoamRefusalForTest &= ~14u;
		classic_foam = !(foam_fault & 8) && Prepare_Classic_Water_Foam() &&
			(foam_depth = Classic_Water_Depth()) && (foam_sampler = Samplers->Sampler(SamplerStates[0])) && (foam_white = Mirrors->White());
		if (!classic_foam) { pixel_engine = foam_plain; foam_fallback = true; }
	}
	// The programs and the pipeline.
	std::string refusal;
	SdlVertexLayout layout;
	if (!Sdl_Vertex_Layout(FVF, layout, refusal)) {
		Refuse_Draw("the vertex format: " + refusal);
		return D3D_OK;
	}
	CombinerDescription combiner;
	VertexPipelineDescription vertex;
	Build_Combiner_Description(combiner);
	combiner.ShadowReceiving = Sun_Receiving(vertex_engine, pixel_engine, target);
	const bool terrain_lighting = vertex_engine == ENGINE_SHADER_NONE && Terrain_Lighting_Receives(pixel_engine,target);
	bool static_lighting = combiner.ShadowReceiving && Static_Lighting_Matches() && BlastLightCount
		&& !Sun_Camera_Space() && vertex_engine == ENGINE_SHADER_NONE && pixel_engine == ENGINE_SHADER_NONE;
	combiner.DrawEffect = SunActive ? SunCasterEffect :
		vertex_engine == ENGINE_SHADER_NONE && pixel_engine == ENGINE_SHADER_NONE ? Draw_Model_Effect() : DRAW_EFFECT_NONE;
	SDL_GPUTexture *model_colour = nullptr; SDL_GPUSampler *model_sampler = nullptr;
	if (combiner.DrawEffect && !SunActive) {
		model_colour = combiner.DrawEffect == DRAW_EFFECT_CLOAK ? Model_Colour() : Mirrors->White();
		model_sampler = Samplers->Sampler(SamplerStates[0]);
		if (!model_colour || !model_sampler) combiner.DrawEffect = DRAW_EFFECT_NONE;
	}
	const unsigned model_fault = combiner.DrawEffect && !SunActive ? ModelRefusalForTest & 12u : 0;
	if (model_fault) ModelRefusalForTest &= ~12u;
	SDL_GPUTexture *sprite_depth=nullptr;
	SDL_GPUSampler *sprite_sampler=nullptr;
	const bool sprite_format=ParticlesAllowed && !SunActive && vertex_engine==ENGINE_SHADER_NONE &&
		pixel_engine==ENGINE_SHADER_NONE && !(FVF&D3DFVF_XYZRHW) && (FVF&D3DFVF_TEXCOUNT_MASK)>=D3DFVF_TEX2;
	const auto source_blend=RenderStates[D3DRS_SRCBLEND],destination_blend=RenderStates[D3DRS_DESTBLEND];
	const bool sprite_blend=RenderStates[D3DRS_ALPHABLENDENABLE] && source_blend!=D3DBLEND_DESTCOLOR &&
		source_blend!=D3DBLEND_ZERO && destination_blend!=D3DBLEND_SRCCOLOR;
	if(sprite_format && sprite_blend) {
		if(FireLookDraw && TextureStageStates[1][D3DTSS_COLOROP]==D3DTOP_DISABLE)
			combiner.FireLook=source_blend==D3DBLEND_ONE?FIRE_LOOK_COLOUR:FIRE_LOOK_ALPHA;
		if(SoftParticlesDraw && Sun_Camera_Space()) {
			SdlMainViewSnapshot depth;
			if(Read_Soft_Depth(depth) && (sprite_sampler=Samplers->Sampler(SamplerStates[0]))) {
				sprite_depth=depth.SampledDepth;
				combiner.SoftParticle=source_blend==D3DBLEND_ONE?SOFT_PARTICLE_COLOUR:SOFT_PARTICLE_ALPHA;
			}
		}
	}
	const unsigned sprite_fault=(combiner.SoftParticle||combiner.FireLook)?SpriteRefusalForTest:0;
	if(combiner.SoftParticle||combiner.FireLook) SpriteRefusalForTest=0;
	combiner.TeamGlow = TeamGlowDraw && TeamGlowAllowed && !SunActive
		&& vertex_engine == ENGINE_SHADER_NONE && pixel_engine == ENGINE_SHADER_NONE && !(FVF & D3DFVF_XYZRHW)
		&& !RenderStates[D3DRS_ALPHABLENDENABLE] && combiner.DrawEffect == DRAW_EFFECT_NONE
		&& SunCasterEffect == DRAW_EFFECT_NONE && Post_Additive_Gain(target) != 1.0f;
	const unsigned team_fault = combiner.TeamGlow ? TeamGlowRefusalForTest & 12u : 0;
	if (team_fault) TeamGlowRefusalForTest &= ~12u;
	combiner.SmokeGlow = SmokeGlow && vertex_engine == ENGINE_SHADER_NONE && pixel_engine == ENGINE_SHADER_NONE
		&& !RenderStates[D3DRS_LIGHTING] && (FVF & D3DFVF_NORMAL) && !(FVF & D3DFVF_XYZRHW);
	if (vertex_engine == ENGINE_SHADER_NONE && !Build_Vertex_Description(vertex, &refusal, static_lighting)) {
		Refuse_Draw(refusal);
		return D3D_OK;
	}
	if (vertex_engine == ENGINE_SHADER_NONE) {
		vertex.SmokeGlow=combiner.SmokeGlow;
		vertex.SoftParticle=combiner.SoftParticle!=SOFT_PARTICLE_NONE;
		vertex.FireLook=combiner.FireLook!=FIRE_LOOK_NONE;
	}
	// The dedicated generated water vertex path deliberately avoids arbitrary engine-program
	// pairing. Only this path may bind native FFT textures to the vertex stage. A sun caster
	// pass keeps the ordinary vertex program its depth-only pixel variant was made against.
	const bool fft_requested = !SunActive && pixel_engine == ENGINE_SHADER_WATER_TRAPEZOID
		&& vertex_engine == ENGINE_SHADER_NONE && !vertex.LightingEnabled
		&& PixelShaderConstants[6][2] > 0.5f && PixelShaderConstants[6][3] > 0.5f;
	bool fft_water = fft_requested && Gpu->Prepare_Ocean(PixelShaderConstants[1][0]*WaterFftSampling::TimeScale,
		WaterPerformanceSettings::Applied().requestedFftResolution);
	if (fft_water) WaterPerformanceSettings::Applied().activeFftResolution = Gpu->Ocean_Configuration().resolution;
	std::string heading_refusal;
	bool wave_heading = fft_water && PixelShaderConstants[WaterWaveHeading::PrevailingRegister][2]>.5f && Textures[WaterWaveHeading::PixelTextureSlot]
		&& Mirrors->Texture(Textures[WaterWaveHeading::PixelTextureSlot],heading_refusal);
	const SdlProgram *fft_vertex = fft_water ? &Programs->Water_Vertex_Program(vertex, wave_heading) : NULL;
	if (fft_vertex && !fft_vertex->Shader && wave_heading) {
		wave_heading=false;fft_vertex=&Programs->Water_Vertex_Program(vertex,false);
	}
	if (fft_vertex && fft_vertex->Shader == NULL) fft_water = false;
	const SdlProgram *vertex_program = vertex_engine != ENGINE_SHADER_NONE
		? &Programs->Engine_Vertex_Program(vertex_engine)
		: fft_water ? fft_vertex : &Programs->Vertex_Program(vertex);
	const SdlProgram *pixel_program = SunActive
		? &Programs->Sun_Pixel_Program(combiner, pixel_engine)
		: pixel_engine != ENGINE_SHADER_NONE
			? &Programs->Engine_Pixel_Program(pixel_engine, combiner.PixelPipeline, wave_heading)
			: &Programs->Pixel_Program(combiner);
	const auto retry_without_heading = [&]() {
		if(!wave_heading)return false;
		wave_heading=false;
		vertex_program=&Programs->Water_Vertex_Program(vertex,false);
		pixel_program=&Programs->Engine_Pixel_Program(pixel_engine,combiner.PixelPipeline,false);
		return vertex_program->Shader && pixel_program->Shader;
	};
	if (!vertex_program->Shader || !pixel_program->Shader) retry_without_heading();
	const auto retry_without_sprites=[&]() {
		if(!combiner.SoftParticle && !combiner.FireLook) return false;
		combiner.SoftParticle=SOFT_PARTICLE_NONE; combiner.FireLook=FIRE_LOOK_NONE;
		vertex.SoftParticle=vertex.FireLook=false; sprite_depth=nullptr;
		vertex_program=&Programs->Vertex_Program(vertex);
		pixel_program=&Programs->Pixel_Program(combiner);
		return vertex_program->Shader && pixel_program->Shader;
	};
	if((!vertex_program->Shader || !pixel_program->Shader || (sprite_fault&11)) &&
		(combiner.SoftParticle||combiner.FireLook)) retry_without_sprites();
	const auto retry_without_model = [&]() {
		if (!combiner.DrawEffect || SunActive) return false;
		combiner.DrawEffect = DRAW_EFFECT_NONE; model_colour = nullptr; model_sampler = nullptr;
		pixel_program = &Programs->Pixel_Program(combiner);
		return pixel_program->Shader != nullptr;
	};
	if (!pixel_program->Shader || (model_fault & 4)) retry_without_model();
	const auto retry_without_team_glow = [&]() {
		if (!combiner.TeamGlow) return false;
		combiner.TeamGlow = false; pixel_program = &Programs->Pixel_Program(combiner);
		return pixel_program->Shader != nullptr;
	};
	if (!pixel_program->Shader || (team_fault & 4)) retry_without_team_glow();
	const auto retry_without_sun = [&](const char *reason) {
		// Generated receivers add an optional program variant. Ground programs share the
		// established engine path; their existing source keeps its own failure handling.
		if (!combiner.ShadowReceiving || pixel_engine != ENGINE_SHADER_NONE || (!vertex_program->Shader && !static_lighting))
			return false;
		Fail_Sun_Receiver(reason);
		combiner.ShadowReceiving = false;
		if (static_lighting) {
			static_lighting = false;
			if (!Build_Vertex_Description(vertex, &refusal)) return false;
			// The rebuilt description starts clean; the sprite and smoke flags set above stay.
			vertex.SmokeGlow=combiner.SmokeGlow;
			vertex.SoftParticle=combiner.SoftParticle!=SOFT_PARTICLE_NONE;
			vertex.FireLook=combiner.FireLook!=FIRE_LOOK_NONE;
			vertex_program = &Programs->Vertex_Program(vertex);
			if (!vertex_program->Shader) return false;
		}
		pixel_program = &Programs->Pixel_Program(combiner);
		return pixel_program->Shader != NULL;
	};
	const auto retry_without_foam = [&]() {
		if (!classic_foam) return false;
		classic_foam = false; foam_fallback = true; foam_depth = nullptr; foam_sampler = nullptr;
		pixel_engine = foam_plain; combiner.ShadowReceiving = false;
		pixel_program = &Programs->Engine_Pixel_Program(pixel_engine, combiner.PixelPipeline);
		return pixel_program->Shader != nullptr;
	};
	if (!pixel_program->Shader || (foam_fault & 2)) retry_without_foam();
	if (!pixel_program->Shader) retry_without_sun("pixel program refused");
	if (!vertex_program->Shader && static_lighting) retry_without_sun("static vertex program refused");
	const SdlProgram *legacy_pixel_program=pixel_program;
	const ShoreRegion *shore_region=NULL;
	SDL_GPUTexture *shore_depth=NULL;
	bool shore_overlay=false;
	if(!SunActive && ShoreActive && ShoreHasTrack && pixel_engine==ENGINE_SHADER_NONE && vertex_engine==ENGINE_SHADER_NONE
		&& RenderStates[D3DRS_FILLMODE]==D3DFILL_SOLID && !RenderStates[D3DRS_ZWRITEENABLE] && RenderStates[D3DRS_ALPHABLENDENABLE]
		&& RenderStates[D3DRS_SRCBLEND]==D3DBLEND_SRCALPHA && RenderStates[D3DRS_DESTBLEND]==D3DBLEND_INVSRCALPHA
		&& !combiner.ShadowReceiving && !combiner.SoftParticle && !combiner.DrawEffect && !combiner.SmokeGlow
		&& combiner.StageCount<=2) {
		WaterShoreOverlay::View view;
		view.colour=reinterpret_cast<std::uintptr_t>(target.Colour);view.depth=reinterpret_cast<std::uintptr_t>(target.Depth);
		view.width=target.Width;view.height=target.Height;
		shore_depth=Gpu->Ready_Scene_Depth(target,view.capture);
		SdlPixelConstants unused={};SdlWaterPixelConstants water;Build_Water_Constants(unused,water);
		memcpy(view.worldFromClip,water.WorldFromClip,sizeof(view.worldFromClip));
		memcpy(view.viewport,water.Viewport,sizeof(view.viewport));
		if(shore_depth) for(const ShoreRegion &region:ShoreRegions) {
			if(WaterShoreOverlay::SameView(view,region.view) && WaterShoreOverlay::Contains(region.patch,ShoreTrack)) {
				// Upload failures are optional-feature failures. Keep the original .wak draw intact.
				SDL_GPUTexture *height=Mirrors->Texture(region.height.get(),refusal);
				SDL_GPUTexture *optical=Mirrors->Texture(region.optical.get(),refusal);
				if(height && optical && height!=target.Colour && height!=target.Depth && optical!=target.Colour && optical!=target.Depth) {
					const SdlProgram &candidate=Programs->Shore_Pixel_Program(combiner);
					if(candidate.Shader) {pixel_program=&candidate;shore_region=&region;shore_overlay=true;}
				}
				break;
			}
		}
	}
	if (vertex_program->Shader == NULL || pixel_program->Shader == NULL) {
		Refuse_Draw(vertex_program->Shader == NULL ? "a vertex program refused" : "a pixel program refused");
		return D3D_OK;
	}
	if (pixel_program->SamplerSlots > SdlRecordedDraw::MAXIMUM_SAMPLERS)
		retry_without_sun("receiver sampler count");
	if (pixel_program->SamplerSlots > SdlRecordedDraw::MAXIMUM_SAMPLERS) retry_without_foam();
	if (pixel_program->SamplerSlots > SdlRecordedDraw::MAXIMUM_SAMPLERS
		|| vertex_program->SamplerSlots > (fft_water ? 5u : 0u)) {
		Refuse_Draw("more sampler slots than a draw binds");
		return D3D_OK;
	}
	const bool modern_water_pixel=pixel_engine==ENGINE_SHADER_WATER_TRAPEZOID || pixel_engine==ENGINE_SHADER_WATER_RIVER;
	if(!Sdl_Draw_Uniform_Buffers_Supported(fft_water,modern_water_pixel,
		vertex_program->UniformBuffers,pixel_program->UniformBuffers))
		if (!retry_without_foam()) retry_without_sun("receiver uniform layout");
	if(!pixel_program->Shader || !Sdl_Draw_Uniform_Buffers_Supported(fft_water,modern_water_pixel,
		vertex_program->UniformBuffers,pixel_program->UniformBuffers)) {
		Refuse_Draw("uniform blocks without an explicit draw binding");
		return D3D_OK;
	}
	// Every pass has the frame's depth-stencil, so every pipeline has its format; a draw with no depth
	// surface bound has D3D9's answer instead, depth and stencil off.
	const RenderUInt32 *states = RenderStates;
	RenderUInt32 without_depth[RENDER_STATE_COUNT];
	if (DepthStencil == NULL && !SunActive) {
		memcpy(without_depth, RenderStates, sizeof(without_depth));
		without_depth[D3DRS_ZENABLE] = D3DZB_FALSE;
		without_depth[D3DRS_ZWRITEENABLE] = 0;
		without_depth[D3DRS_STENCILENABLE] = 0;
		states = without_depth;
	}
	RenderUInt32 caster_states[RENDER_STATE_COUNT];
	if (SunActive) {
		memcpy(caster_states, states, sizeof(caster_states));
		caster_states[D3DRS_ZENABLE] = D3DZB_TRUE;
		caster_states[D3DRS_ZWRITEENABLE] = 1;
		caster_states[D3DRS_STENCILENABLE] = 0;
		states = caster_states;
	}
	// The modern flat-water shader already refracts and attenuates the scene. The legacy
	// destination-alpha mask would blend the unattenuated riverbed into it a second time.
	RenderUInt32 water_states[RENDER_STATE_COUNT];
	if (pixel_engine == ENGINE_SHADER_WATER_TRAPEZOID && states[D3DRS_SRCBLEND] == D3DBLEND_DESTALPHA
		&& states[D3DRS_DESTBLEND] == D3DBLEND_INVDESTALPHA) {
		memcpy(water_states, states, sizeof(water_states));
		water_states[D3DRS_SRCBLEND] = D3DBLEND_SRCALPHA;
		water_states[D3DRS_DESTBLEND] = D3DBLEND_INVSRCALPHA;
		states = water_states;
	}
	const float additive_gain = Post_Additive_Gain(target);
	const bool additive_glow = GlowDraw && additive_gain != 1.0f && !(FVF & D3DFVF_XYZRHW) &&
		states[D3DRS_ALPHABLENDENABLE] && states[D3DRS_SRCBLEND] == D3DBLEND_ONE &&
		states[D3DRS_DESTBLEND] == D3DBLEND_ONE && states[D3DRS_BLENDOP] == D3DBLENDOP_ADD;
	RenderUInt32 glow_states[RENDER_STATE_COUNT];
	if (additive_glow) {
		memcpy(glow_states, states, sizeof(glow_states));
		glow_states[D3DRS_SRCBLEND] = D3DBLEND_BLENDFACTOR;
		states = glow_states;
	}
	RenderUInt32 foam_plain_states[RENDER_STATE_COUNT];
	const auto restore_plain_foam_blend = [&]() {
		// The CPU foam branch replaced the shoreline's destination-alpha feather
		// with depth-derived source alpha. A late optional refusal restores EA's pair.
		if (foam_fallback && (RenderStates[D3DRS_TEXTUREFACTOR] >> 24) != 0 &&
			RenderStates[D3DRS_SRCBLEND] == D3DBLEND_SRCALPHA && RenderStates[D3DRS_DESTBLEND] == D3DBLEND_INVSRCALPHA) {
			std::memcpy(foam_plain_states, states, sizeof(foam_plain_states));
			foam_plain_states[D3DRS_SRCBLEND] = D3DBLEND_DESTALPHA;
			foam_plain_states[D3DRS_DESTBLEND] = D3DBLEND_INVDESTALPHA;
			states = foam_plain_states;
		}
	};
	restore_plain_foam_blend();
	SdlPipelineKey key;
	if (!Sdl_Pipeline_Key(states, call.Type, vertex_program->Shader, pixel_program->Shader, FVF,
		SdlGpuFrame::Target_Colour_Format(target), Gpu->Target_Depth_Format(target), key, refusal)) {
		Refuse_Draw("the pipeline: " + refusal);
		return D3D_OK;
	}
	phases.Mark("target+programs");
	SdlRecordedDraw draw;
	memset(&draw, 0, sizeof(draw));
	draw.Pipeline = ((sprite_fault&4) && (combiner.SoftParticle||combiner.FireLook)) ||
		((model_fault & 8) && combiner.DrawEffect && !SunActive) || ((team_fault & 8) && combiner.TeamGlow) ||
		((foam_fault & 4) && classic_foam) ? nullptr :
		Pipelines->Pipeline(key, combiner.ShadowReceiving && pixel_engine == ENGINE_SHADER_NONE);
	if (!draw.Pipeline && retry_without_heading()) {
		if (Sdl_Pipeline_Key(states, call.Type, vertex_program->Shader, pixel_program->Shader, FVF,
			SdlGpuFrame::Target_Colour_Format(target), Gpu->Target_Depth_Format(target), key, refusal))
			draw.Pipeline = Pipelines->Pipeline(key);
	}
	if(!draw.Pipeline && retry_without_sprites()) {
		if(Sdl_Pipeline_Key(states,call.Type,vertex_program->Shader,pixel_program->Shader,FVF,
			SdlGpuFrame::Target_Colour_Format(target),Gpu->Target_Depth_Format(target),key,refusal))
			draw.Pipeline=Pipelines->Pipeline(key);
	}
	if (!draw.Pipeline && retry_without_model()) {
		legacy_pixel_program = pixel_program;
		if (Sdl_Pipeline_Key(states, call.Type, vertex_program->Shader, pixel_program->Shader, FVF,
			SdlGpuFrame::Target_Colour_Format(target), Gpu->Target_Depth_Format(target), key, refusal))
			draw.Pipeline = Pipelines->Pipeline(key);
	}
	if (!draw.Pipeline && retry_without_team_glow()) {
		legacy_pixel_program = pixel_program;
		if (Sdl_Pipeline_Key(states, call.Type, vertex_program->Shader, pixel_program->Shader, FVF,
			SdlGpuFrame::Target_Colour_Format(target), Gpu->Target_Depth_Format(target), key, refusal))
			draw.Pipeline = Pipelines->Pipeline(key);
	}
	if (!draw.Pipeline && retry_without_foam()) {
		restore_plain_foam_blend();
		legacy_pixel_program = pixel_program;
		if (Sdl_Pipeline_Key(states,call.Type,vertex_program->Shader,pixel_program->Shader,FVF,
			SdlGpuFrame::Target_Colour_Format(target),Gpu->Target_Depth_Format(target),key,refusal))
			draw.Pipeline = Pipelines->Pipeline(key);
	}
	if (!draw.Pipeline && retry_without_sun("pipeline refused")) {
		if (Sdl_Pipeline_Key(states, call.Type, vertex_program->Shader, pixel_program->Shader, FVF,
			SdlGpuFrame::Target_Colour_Format(target), Gpu->Target_Depth_Format(target), key, refusal))
			draw.Pipeline = Pipelines->Pipeline(key);
	}
	if(!draw.Pipeline && shore_overlay) {
		shore_overlay=false;pixel_program=legacy_pixel_program;
		if(Sdl_Pipeline_Key(states,call.Type,vertex_program->Shader,pixel_program->Shader,FVF,
			SdlGpuFrame::Target_Colour_Format(target),Gpu->Target_Depth_Format(target),key,refusal))
			draw.Pipeline=Pipelines->Pipeline(key);
	}
	phases.Mark("pipeline");
	if (draw.Pipeline == NULL) {
		Refuse_Draw("the GPU refused a pipeline");
		return D3D_OK;
	}

	// The vertex and index sources.
	const bool user = call.UserVertices != NULL;
	const unsigned int stride = user ? call.UserStride : StreamStrides[0];
	PosixVertexBuffer9 *vertex_buffer = user ? NULL : static_cast<PosixVertexBuffer9 *>(Streams[0]);
	PosixIndexBuffer9 *index_buffer = call.Indexed ? static_cast<PosixIndexBuffer9 *>(Indices) : NULL;
	if ((!user && vertex_buffer == NULL) || (call.Indexed && index_buffer == NULL)) {
		if (SunActive) SunFailed = true;
		return D3DERR_INVALIDCALL;
	}
	if (stride != layout.Stride) {
		Refuse_Draw("a stream stride that is not the FVF's");
		return D3D_OK;
	}
	const bool fan = call.Type == D3DPT_TRIANGLEFAN;
	const bool stage_vertices = user || is_dynamic(vertex_buffer);
	const bool stage_indices = call.Indexed && (fan || is_dynamic(index_buffer));
	const unsigned int index_size = (call.Indexed && index_buffer->format() == D3DFMT_INDEX32) ? 4 : 2;
	const bool water_draw = pixel_engine == ENGINE_SHADER_WATER_TRAPEZOID || pixel_engine == ENGINE_SHADER_WATER_RIVER;
	const auto &water_settings = WaterPerformanceSettings::Applied();
	const bool ssr_colour = water_settings.sceneReflections && PixelShaderConstants[95][3] > .5f;
	const bool water_colour = WaterPerformanceSettings::SceneColourRequired(water_settings.refraction, ssr_colour);
	if (water_draw) Gpu->Prepare_Water_Snapshot(target, water_colour, true);
	SDL_GPUTexture *water_background = water_draw && water_colour ? Gpu->Water_Background(target) : NULL;
	SDL_GPUTexture *water_depth = water_draw ? Gpu->Water_Depth(target) : NULL;
	bool water_history = water_draw && Water_Foam_History_Available();
	draw.VertexSamplerCount = vertex_program->SamplerSlots;
	for (unsigned int slot = 0; slot < draw.VertexSamplerCount && slot < 3; ++slot) {
		draw.VertexTextures[slot] = Gpu->Ocean_Map(slot * 2);
		draw.VertexSamplers[slot] = Gpu->Ocean_Sampler();
	}

	bool water_heading=false;
	// The GPU copies.  Bringing one up to date can flush the batch, which leaves the ones already asked
	// for marked as used by the batch before: so ask again until a round flushes nothing.
	for (int round = 0; round < 3; ++round) {
		const uint64_t batch = Gpu->Batch();
		++phases.Rounds;
		water_heading=false;
		draw.SamplerCount = pixel_program->SamplerSlots;
		for (unsigned int slot = 0; slot < pixel_program->SamplerSlots; ++slot) {
			const int texture_stage = pixel_program->SlotTexture[slot];
			const int sampler_stage = pixel_program->SlotSampler[slot];
			if (texture_stage == 8 && combiner.DrawEffect && !SunActive) {
				draw.Textures[slot] = model_colour; draw.Samplers[slot] = model_sampler;
				if (!draw.Textures[slot] || !draw.Samplers[slot]) {
					Refuse_Draw("model effect scene binding"); return D3D_OK;
				}
				continue;
			}
			if (classic_foam && texture_stage == 7) {
				draw.Textures[slot] = foam_depth; draw.Samplers[slot] = foam_sampler; continue;
			}
			if (classic_foam && texture_stage == 4) {
				draw.Textures[slot] = foam_white; draw.Samplers[slot] = foam_sampler; continue;
			}
			// Ground programs declare these slots even when their receiving strength is zero.
			// Bind neutral textures then, never material textures or the active attachment.
			const bool ground = EngineShader_Paints_Ground(static_cast<EngineShaderProgram>(pixel_engine));
			if (texture_stage == 5 && (combiner.ShadowReceiving || ground || classic_foam)) {
				draw.Textures[slot] = combiner.ShadowReceiving ? Sun_Texture() : Mirrors->White();
				draw.Samplers[slot] = combiner.ShadowReceiving ? Sun_Sampler() : Samplers->Sampler(SamplerStates[0]);
				if (!draw.Textures[slot] || !draw.Samplers[slot]) {
					if (combiner.ShadowReceiving) {
						Fail_Sun_Receiver("depth texture or sampler unavailable");
						return Gpu_Draw(call); // the failure latch bounds this retry
					}
					Refuse_Draw("sun receiver binding");
					return D3D_OK;
				}
				continue;
			}
			if (texture_stage == 6 && (combiner.ShadowReceiving || ground || classic_foam)) {
				const bool smoke = combiner.ShadowReceiving && Gpu->Sun_Smoke_Texture();
				draw.Textures[slot] = smoke ? Gpu->Sun_Smoke_Texture() : Mirrors->White();
				draw.Samplers[slot] = smoke ? Gpu->Sun_Smoke_Sampler() : Samplers->Sampler(SamplerStates[0]);
				if (!draw.Textures[slot] || !draw.Samplers[slot]) {
					Refuse_Draw("smoke receiver binding");
					return D3D_OK;
				}
				continue;
			}
			if (water_draw && wave_heading && texture_stage == WaterWaveHeading::PixelTextureSlot) {
				SDL_GPUTexture *heading=Mirrors->Texture(Textures[WaterWaveHeading::PixelTextureSlot],refusal);
				if(heading==target.Colour || heading==target.Depth) heading=NULL;
				RenderUInt32 states[SAMPLER_STATE_COUNT];memcpy(states,SamplerStates[0],sizeof(states));
				states[D3DSAMP_ADDRESSU]=states[D3DSAMP_ADDRESSV]=D3DTADDRESS_CLAMP;
				states[D3DSAMP_MINFILTER]=states[D3DSAMP_MAGFILTER]=D3DTEXF_POINT;states[D3DSAMP_MIPFILTER]=D3DTEXF_NONE;
				draw.Samplers[slot]=Samplers->Sampler(states);draw.Textures[slot]=heading?heading:Mirrors->White();
				water_heading=heading && draw.Samplers[slot];
				if(!draw.Textures[slot] || !draw.Samplers[slot])return D3D_OK;
				if(draw.VertexSamplerCount>WaterWaveHeading::VertexTextureSlot) {
					draw.VertexTextures[WaterWaveHeading::VertexTextureSlot]=draw.Textures[slot];
					draw.VertexSamplers[WaterWaveHeading::VertexTextureSlot]=draw.Samplers[slot];
				}
				continue;
			}
			if (water_draw && texture_stage >= 8 && texture_stage < 14) {
				draw.Textures[slot] = fft_water ? Gpu->Ocean_Map(texture_stage - 8) : Mirrors->White();
				draw.Samplers[slot] = fft_water ? Gpu->Ocean_Sampler() : Samplers->Sampler(SamplerStates[0]);
				if (!draw.Textures[slot] || !draw.Samplers[slot]) return D3D_OK;
				continue;
			}
			if(combiner.SoftParticle && texture_stage==7) {
				draw.Textures[slot]=sprite_depth; draw.Samplers[slot]=sprite_sampler;
				if(!sprite_depth || !sprite_sampler) return D3D_OK;
				continue;
			}
			if (texture_stage < 0 || texture_stage >= SAMPLER_COUNT || sampler_stage < 0 || sampler_stage >= SAMPLER_COUNT) {
				Refuse_Draw("a program slot past the device's stages");
				return D3D_OK;
			}
			IDirect3DBaseTexture9 *texture = water_draw && texture_stage == 14 && !water_history ? NULL : Textures[texture_stage];
			if(shore_region && pixel_program!=legacy_pixel_program && texture_stage==2) texture=shore_region->height.get();
			if(shore_region && pixel_program!=legacy_pixel_program && texture_stage==4) texture=shore_region->optical.get();
			double since = phases.Now();
			draw.Textures[slot] = shore_region && pixel_program!=legacy_pixel_program && texture_stage==6
				? (shore_depth ? shore_depth : Mirrors->White())
				: water_draw && texture_stage == 5
				? (water_background ? water_background : Mirrors->White())
				: water_draw && texture_stage == 6
				? (water_depth ? water_depth : Mirrors->White())
				: (texture != NULL ? Mirrors->Texture(texture, refusal) : Mirrors->White());
			SDL_GPUTexture *standIn = nullptr;
			if (Post_Texture(texture, standIn)) draw.Textures[slot] = standIn;
			phases.Part(0, since);
			if (water_draw && texture_stage == 14 && (draw.Textures[slot] == NULL
				|| draw.Textures[slot] == target.Colour || draw.Textures[slot] == target.Depth)) {
				// Failure of an optional history upload must retain the working water fallback.
				water_history = false;
				draw.Textures[slot] = Mirrors->White();
			}
			if(shore_region && pixel_program!=legacy_pixel_program && (texture_stage==2||texture_stage==4||texture_stage==6)
				&& (!draw.Textures[slot]||draw.Textures[slot]==target.Colour||draw.Textures[slot]==target.Depth)) {
				shore_overlay=false;draw.Textures[slot]=Mirrors->White();
			}
			if (draw.Textures[slot] != NULL && (draw.Textures[slot] == target.Colour || draw.Textures[slot] == target.Depth)) {
				// Undefined in D3D9, and an error on SDL3 GPU: the pass would read what it writes.
				Refuse_Draw("sampling the render target it draws into");
				return D3D_OK;
			}
			if (draw.Textures[slot] == NULL) {
				Refuse_Draw("the texture: " + refusal);
				return D3D_OK;
			}
			since = phases.Now();
			RenderUInt32 water_sampler[SAMPLER_STATE_COUNT];
			const RenderUInt32 *sampler_states = SamplerStates[sampler_stage];
			if ((water_draw && (texture_stage == 2 || texture_stage == 4 || texture_stage == 5 || texture_stage == 6 || texture_stage == 7 || texture_stage == 14))
				|| (shore_region && pixel_program!=legacy_pixel_program && (texture_stage==2||texture_stage==4||texture_stage==6))) {
				memcpy(water_sampler, sampler_states, sizeof(water_sampler));
				sampler_states = water_sampler;
				water_sampler[D3DSAMP_ADDRESSU] = water_sampler[D3DSAMP_ADDRESSV]
					= texture_stage == 7 ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP;
				water_sampler[D3DSAMP_MINFILTER] = water_sampler[D3DSAMP_MAGFILTER]
					= texture_stage == 6 ? D3DTEXF_POINT : D3DTEXF_LINEAR;
				water_sampler[D3DSAMP_MIPFILTER] = texture_stage == 7 ? D3DTEXF_LINEAR : D3DTEXF_NONE;
			}
			draw.Samplers[slot] = Samplers->Sampler(sampler_states);
			phases.Part(1, since);
			if (draw.Samplers[slot] == NULL) {
				Refuse_Draw("the sampler: " + Samplers->Refusal());
				return D3D_OK;
			}
		}
		if (draw.VertexSamplerCount > 3) {
			// The cage reads the same terrain resource as pixel stage 2. Resolve it
			// inside this retry loop: updating a mirror can flush the current batch.
			const double texture_since=phases.Now();
			draw.VertexTextures[3]=Textures[2] ? Mirrors->Texture(Textures[2],refusal) : Mirrors->White();
			phases.Part(0,texture_since);
			if (!draw.VertexTextures[3]) { Refuse_Draw("the vertex terrain texture: "+refusal);return D3D_OK; }
			if (draw.VertexTextures[3]==target.Colour || draw.VertexTextures[3]==target.Depth) {
				Refuse_Draw("sampling the render target as vertex terrain");return D3D_OK;
			}
			RenderUInt32 terrain_sampler[SAMPLER_STATE_COUNT];
			memcpy(terrain_sampler,SamplerStates[2],sizeof(terrain_sampler));
			terrain_sampler[D3DSAMP_ADDRESSU]=terrain_sampler[D3DSAMP_ADDRESSV]=D3DTADDRESS_CLAMP;
			terrain_sampler[D3DSAMP_MINFILTER]=terrain_sampler[D3DSAMP_MAGFILTER]=D3DTEXF_LINEAR;
			terrain_sampler[D3DSAMP_MIPFILTER]=D3DTEXF_NONE;
			const double sampler_since=phases.Now();
			draw.VertexSamplers[3]=Samplers->Sampler(terrain_sampler);
			phases.Part(1,sampler_since);
			if (!draw.VertexSamplers[3]) { Refuse_Draw("the vertex terrain sampler: "+Samplers->Refusal());return D3D_OK; }
		}
		const double buffers_since = phases.Now();
		if (!stage_vertices) {
			draw.VertexBuffer = Mirrors->Buffer(vertex_buffer, vertex_buffer->storage(), refusal);
		}
		if (call.Indexed && !stage_indices) {
			draw.IndexBuffer = Mirrors->Buffer(index_buffer, index_buffer->storage(), refusal);
		}
		phases.Part(2, buffers_since);
		if ((!stage_vertices && draw.VertexBuffer == NULL) || (call.Indexed && !stage_indices && draw.IndexBuffer == NULL)) {
			Refuse_Draw("the buffer: " + refusal);
			return D3D_OK;
		}
		if (Gpu->Batch() == batch) {
			break;
		}
	}

	phases.Mark("copies");
	// The vertices: a static buffer's copy is bound where the stream points, and a dynamic buffer's or
	// the caller's bytes are staged.  An indexed draw reads vertices MinVertex to MinVertex + VertexCount - 1 past
	// its base, and only those are staged: the stream is then bound MinVertex vertices before them, so each index
	// still lands on its own vertex.  The engine's dynamic buffer is one buffer filled front to back through a
	// frame, and copying from the base instead (every vertex before MinVertex too) copied the whole buffer so far
	// on every draw: in a particle-heavy frame nine bytes in ten were never read, and a Steam Deck's frames went from
	// 15 to 60 ms and more.  The binding cannot start before the stream does, so a draw whose vertices would land
	// too near its start still stages from its base, as before.
	if (stage_vertices) {
		unsigned int first = 0;
		unsigned int count = reads;
		unsigned int skipped = 0;		// vertices before MinVertex, not staged
		if (!user) {
			if (call.Indexed && call.BaseVertex < 0) {
				Refuse_Draw("a negative base vertex into a dynamic buffer");
				return D3D_OK;
			}
			first = call.Indexed ? (unsigned int)call.BaseVertex : call.StartVertex;
			count = call.Indexed ? call.MinVertex + call.VertexCount : reads;
			if (call.Indexed) {
				skipped = call.MinVertex;
			}
		}
#ifndef NDEBUG
		// Debug builds check what the staging rests on: no index of the draw below MinVertex, none past its range.
		if (!user && call.Indexed) {
			const size_t index_start = (size_t)call.StartIndex * index_size;
			if (index_start + (size_t)reads * index_size <= index_buffer->storage().length()) {
				const uint8_t *indices = index_buffer->storage().bytes() + index_start;
				for (unsigned int k = 0; k < reads; ++k) {
					const unsigned int index = index_size == 4 ? ((const uint32_t *)indices)[k] : ((const uint16_t *)indices)[k];
					if (index < call.MinVertex || index >= call.MinVertex + call.VertexCount) {
						fprintf(stderr, "PosixDevice9: a draw reads index %u outside MinVertex %u + VertexCount %u (start index %u, "
							"%u primitives, base vertex %d, programs %s | %s)\n", index, call.MinVertex, call.VertexCount,
							call.StartIndex, call.PrimitiveCount, call.BaseVertex, vertex_program->Key.c_str(), pixel_program->Key.c_str());
						abort();
					}
				}
			}
		}
#endif
		const size_t start = user ? 0 : (size_t)StreamOffsets[0] + (size_t)first * stride;
		const size_t size = (size_t)count * stride;
		if (!user && start + size > vertex_buffer->storage().length()) {
			if (SunActive) SunFailed = true;
			return D3DERR_INVALIDCALL;
		}
		const uint8_t *source = user ? (const uint8_t *)call.UserVertices : vertex_buffer->storage().bytes() + start;
		const size_t shift = (size_t)skipped * stride;
		uint32_t staged = 0;
		if (shift != 0 && Gpu->Stage_Offset_Next() >= shift) {
			memcpy(Gpu->Stage((uint32_t)(size - shift), staged), source + shift, size - shift);
			draw.VertexOffset = staged - (uint32_t)shift;
		}
		else {
			memcpy(Gpu->Stage((uint32_t)size, staged), source, size);
			draw.VertexOffset = staged;
		}
		draw.First = 0;
		draw.BaseVertex = 0;
	}
	else {
		draw.VertexOffset = StreamOffsets[0];
		draw.First = call.StartVertex;
		draw.BaseVertex = call.BaseVertex;
	}

	// The indices.
	if (call.Indexed) {
		const size_t start = (size_t)call.StartIndex * index_size;
		if (start + (size_t)reads * index_size > index_buffer->storage().length()) {
			if (SunActive) SunFailed = true;
			return D3DERR_INVALIDCALL;
		}
		const uint8_t *source = index_buffer->storage().bytes() + start;
		draw.IndexSize = index_size;
		if (fan) {
			draw.Count = call.PrimitiveCount * 3;
			uint8_t *list = Gpu->Stage(draw.Count * index_size, draw.IndexOffset);
			if (index_size == 4) {
				expand_fan((const uint32_t *)source, 0, call.PrimitiveCount, (uint32_t *)list);
			}
			else {
				expand_fan((const uint16_t *)source, 0, call.PrimitiveCount, (uint16_t *)list);
			}
			draw.First = 0;
		}
		else if (stage_indices) {
			draw.Count = reads;
			memcpy(Gpu->Stage(reads * index_size, draw.IndexOffset), source, (size_t)reads * index_size);
			draw.First = 0;
		}
		else {
			draw.Count = reads;
			draw.IndexOffset = 0;
			draw.First = call.StartIndex;
		}
	}
	else if (fan) {
		// Staged vertices start at the fan's first; a static buffer's copy is indexed from its start.
		const unsigned int first = stage_vertices ? 0 : call.StartVertex;
		draw.Count = call.PrimitiveCount * 3;
		if (first + reads > 0xFFFF) {
			draw.IndexSize = 4;
			expand_fan((const uint32_t *)NULL, first, call.PrimitiveCount, (uint32_t *)Gpu->Stage(draw.Count * 4, draw.IndexOffset));
		}
		else {
			draw.IndexSize = 2;
			expand_fan((const uint16_t *)NULL, first, call.PrimitiveCount, (uint16_t *)Gpu->Stage(draw.Count * 2, draw.IndexOffset));
		}
		draw.First = 0;
	}
	else {
		draw.Count = reads;
	}

	Trace_Draw_If_Asked(call, vertex_program->Key + " | " + pixel_program->Key,
		vertex_buffer, stride);
	if (Capture_Is_Asked()) {
		// The signature: both programs' keys, and the pipeline key's bytes (the pipeline's states, formats
		// and target format), so every pipeline the game makes has a draw to replay.  The key's shaders are
		// left out of the hash: they are the programs already named, and their addresses change run to run.
		SdlPipelineKey stable = key;
		stable.VertexShader = NULL;
		stable.PixelShader = NULL;
		uint64_t hash = 14695981039346656037ull;
		const uint8_t *key_bytes = (const uint8_t *)&stable;
		for (size_t i = 0; i < sizeof(stable); ++i) {
			hash = (hash ^ key_bytes[i]) * 1099511628211ull;
		}
		char pipeline[40];
		snprintf(pipeline, sizeof(pipeline), " | pipeline %016llx", (unsigned long long)hash);
		unsigned int sampled = 0;
		for (unsigned int slot = 0; slot < pixel_program->SamplerSlots; ++slot) {
			sampled |= 1u << pixel_program->SlotTexture[slot];
		}
		Capture_Draw(call, vertex_program->Key + " | " + pixel_program->Key + pipeline, stride, reads, sampled,
			target.Width, target.Height);
	}

	phases.Mark("staging");
	// The constants, pushed only when they change.
	SdlVertexConstants vertex_constants;
	SdlPixelConstants pixel_constants;
	if (vertex_program->UniformBuffers != 0 && vertex_engine == ENGINE_SHADER_NONE) {
		Build_Constants(vertex_constants, pixel_constants, static_lighting);
	} else {
		// Engine programs read their register bank; shaders without vertex uniforms need no block.
		Build_Pixel_Constants(pixel_constants);
	}
	if (vertex_program->UniformBuffers != 0 && vertex_engine != ENGINE_SHADER_NONE) {
		// A transcribed vertex program reads the engine's own register bank, c0 to c95, as its b0.
		const uint32_t size = ENGINE_SHADER_CONSTANTS * sizeof(VertexShaderConstants[0]);
		draw.VertexConstants = Gpu->Constants(0, VertexShaderConstants, size);
		draw.VertexConstantsSize = size;
	}
	else if (vertex_program->UniformBuffers != 0) {
		draw.VertexConstants = Gpu->Constants(0, &vertex_constants, sizeof(vertex_constants));
		draw.VertexConstantsSize = sizeof(vertex_constants);
	}
	if (pixel_program->UniformBuffers != 0 &&
		(pixel_engine == ENGINE_SHADER_WATER_TRAPEZOID || pixel_engine == ENGINE_SHADER_WATER_RIVER)) {
		SdlWaterPixelConstants water;
		Build_Water_Constants(pixel_constants, water);
		if (fft_water && !Textures[2]) water.TerrainParameters[3]=0.0f;
		water.SceneParameters[0] = water_background ? 1.0f : 0.0f;
		water.SceneParameters[1] = 1.0f / (float)target.Width;
		water.SceneParameters[2] = 1.0f / (float)target.Height;
		water.SceneParameters[3] = water_depth ? 1.0f : 0.0f;
		water.FftParameters[0] = fft_water ? 1.0f : 0.0f;
		water.FftParameters[2] = water_heading ? 1.0f : 0.0f;
		water.FftParameters[3] = water_heading ? PixelShaderConstants[WaterWaveHeading::PrevailingRegister][0] : 0.0f;
		water.FoamFillLights[3][3] = water_heading ? PixelShaderConstants[WaterWaveHeading::PrevailingRegister][1] : 0.0f;
		if (!water_history) water.FoamHistoryParameters[0] = 0.0f;
		if(pixel_program->UniformBuffers==4) {
			SdlWaterVisualPixelConstants visual;
			Build_Water_Visual_Constants(water,visual);
			draw.PixelConstants=Gpu->Constants(1,&visual,sizeof(visual));
			draw.PixelConstantsSize=sizeof(visual);
			for(unsigned block=0;block<WaterHullVisualLayout::BlockCount;++block) {
				const unsigned first=WaterHullVisualLayout::PacketRegister+WaterHullVisualLayout::BlockOffset(block);
				const unsigned bytes=WaterHullVisualLayout::BlockRegisters(block)*16;
				draw.PixelWaterConstants[block]=Gpu->Constants(1,PixelShaderConstants[first],bytes,block+1);
				draw.PixelWaterConstantsSize[block]=bytes;
			}
		} else {
			draw.PixelConstants = Gpu->Constants(1, &water, sizeof(water));
			draw.PixelConstantsSize = sizeof(water);
		}
		if (fft_water) {
			// The generated water vertex program reads precisely the same per-draw hulls and
			// water time as its pixel program. Alias the recorded bytes so a later object's
			// constants cannot change already queued displacement or its matching normals.
			draw.VertexWaterConstants = draw.PixelConstants;
			draw.VertexWaterConstantsSize = sizeof(SdlWaterPixelConstants);
		}
	}
	else if(pixel_program->UniformBuffers!=0 && shore_region && pixel_program!=legacy_pixel_program) {
		SdlShorePixelConstants shore={};shore.Combiner=pixel_constants;
		memcpy(shore.WorldFromClip,shore_region->view.worldFromClip,sizeof(shore.WorldFromClip));
		memcpy(shore.Viewport,shore_region->view.viewport,sizeof(shore.Viewport));
		memcpy(shore.Terrain,shore_region->terrain,sizeof(shore.Terrain));
		shore.Scene[1]=1.0f/target.Width;shore.Scene[2]=1.0f/target.Height;shore.Scene[3]=shore_overlay?1.0f:0.0f;
		shore.Surface[0]=ShoreTrack.level;shore.Surface[1]=ShoreTrack.level+1.5f;shore.Surface[2]=1;
		draw.PixelConstants=Gpu->Constants(1,&shore,sizeof(shore));draw.PixelConstantsSize=sizeof(shore);
	}
	else if (pixel_program->UniformBuffers != 0
		&& (pixel_engine != ENGINE_SHADER_NONE || combiner.ShadowReceiving || combiner.DrawEffect || combiner.SoftParticle)) {
		SdlEnginePixelConstants engine_constants;
		memset(&engine_constants, 0, sizeof(engine_constants));
		engine_constants.Combiner = pixel_constants;
		if (combiner.ShadowReceiving) Build_Sun_Constants(engine_constants);
		if (terrain_lighting) {
			// Tiles already omitted baked point lights; a later optional shadow failure must not lose their packet.
			if (!combiner.ShadowReceiving) Build_Terrain_Light_View(engine_constants);
			Build_Light_Constants(engine_constants);
		} else if (combiner.ShadowReceiving) {
			if (EngineShader_Paints_Ground(static_cast<EngineShaderProgram>(pixel_engine)))
				Build_Light_Constants(engine_constants,false);
			else if (vertex_engine == ENGINE_SHADER_NONE && pixel_engine == ENGINE_SHADER_NONE && Static_Lighting_Matches())
				Build_Light_Constants(engine_constants);
		}
		if(combiner.SoftParticle) {
			const auto &projection=Transforms[D3DTS_PROJECTION];
			engine_constants.SoftParticleDepth[0]=projection._34*projection._43;
			engine_constants.SoftParticleDepth[1]=projection._34;
			engine_constants.SoftParticleDepth[2]=projection._33;
			engine_constants.SoftParticleDepth[3]=1.0f/12.0f;
		}
		if (combiner.DrawEffect && SunActive) {
			engine_constants.DrawEffectParameters[0] = SunCasterCorner[0];
			engine_constants.DrawEffectParameters[1] = SunCasterCorner[1];
			engine_constants.DrawEffectParameters[3] = SunCasterOpacity;
		}
		else if (combiner.DrawEffect) Build_Model_Constants(engine_constants, combiner.ShadowReceiving);
		if (classic_foam) Build_Main_View_Constants(engine_constants, combiner.ShadowReceiving);
		draw.PixelConstants = Gpu->Constants(1, &engine_constants, sizeof(engine_constants));
		draw.PixelConstantsSize = sizeof(engine_constants);
	}
	else if (pixel_program->UniformBuffers != 0) {
		draw.PixelConstants = Gpu->Constants(1, &pixel_constants, sizeof(pixel_constants));
		draw.PixelConstantsSize = sizeof(pixel_constants);
	}

	// D3D9's pixel centres are at integer coordinates, SDL3 GPU's (Metal's, Vulkan's) at half-integers:
	// the viewport moves half a pixel right and down, as dx11backend's Set_Viewport does.  The scissor
	// keeps the draw inside the viewport D3D9 would have clipped it to.
	draw.Viewport[0] = (float)Viewport.X + 0.5f;
	draw.Viewport[1] = (float)Viewport.Y + 0.5f;
	draw.Viewport[2] = (float)Viewport.Width;
	draw.Viewport[3] = (float)Viewport.Height;
	draw.Viewport[4] = Viewport.MinZ;
	draw.Viewport[5] = Viewport.MaxZ;
	// The scissor is the viewport cut to the target: SDL3 GPU validates it against the attachment, and
	// D3D9 draws nothing outside the target either.
	const int32_t right = (int32_t)(Viewport.X + Viewport.Width) < (int32_t)target.Width
		? (int32_t)(Viewport.X + Viewport.Width) : (int32_t)target.Width;
	const int32_t bottom = (int32_t)(Viewport.Y + Viewport.Height) < (int32_t)target.Height
		? (int32_t)(Viewport.Y + Viewport.Height) : (int32_t)target.Height;
	draw.Scissor[0] = (int32_t)Viewport.X;
	draw.Scissor[1] = (int32_t)Viewport.Y;
	draw.Scissor[2] = right > draw.Scissor[0] ? right - draw.Scissor[0] : 0;
	draw.Scissor[3] = bottom > draw.Scissor[1] ? bottom - draw.Scissor[1] : 0;
	if (draw.Scissor[2] == 0 || draw.Scissor[3] == 0) {
		return D3D_OK;		// the viewport is off the target: nothing to draw
	}
	phases.Mark("constants");
	Gpu->Set_Target(target);
	draw.StencilReference = RenderStates[D3DRS_STENCILREF] & 0xFF;
	draw.BlendFactor = RenderStates[D3DRS_BLENDFACTOR];
	if (additive_glow) {
		draw.FloatBlendFactor = true;
		draw.BlendConstants[0] = draw.BlendConstants[1] = draw.BlendConstants[2] = additive_gain;
		draw.BlendConstants[3] = 1;
	}
	Gpu->Record_Draw(draw);
	if (combiner.ShadowReceiving) {
		if (pixel_engine == ENGINE_SHADER_NONE) ++SunSolidReceivers;
		else ++SunGroundReceivers;
		if (Sun_Camera_Space()) ++SunCameraReceivers;
		if (RenderStates[D3DRS_ALPHABLENDENABLE]) ++SunAlphaReceivers;
	}
	if (SunActive && combiner.DrawEffect == DRAW_EFFECT_CLOAK_SHADOW) ++SunCloakCasters;
	// Latch only a genuinely accepted modern flat-water draw with the actual scene snapshot.
	// The ledger lasts one WaterRender call, includes actual targets, and owns texture references.
	if(ShoreActive && ShoreHasPatch && pixel_engine==ENGINE_SHADER_WATER_TRAPEZOID && water_depth
		&& PixelShaderConstants[6][2]>.5f && PixelShaderConstants[6][3]>.5f && PixelShaderConstants[5][3]>.5f
		&& PixelShaderConstants[1][1]<.5f && RenderStates[D3DRS_FILLMODE]==D3DFILL_SOLID && Textures[2] && Textures[4]) {
		ShoreRegion region;region.patch=ShorePatch;
		region.view.colour=reinterpret_cast<std::uintptr_t>(target.Colour);region.view.depth=reinterpret_cast<std::uintptr_t>(target.Depth);
		region.view.width=target.Width;region.view.height=target.Height;
		if(Gpu->Ready_Scene_Depth(target,region.view.capture)==water_depth) {
			SdlWaterPixelConstants water;Build_Water_Constants(pixel_constants,water);
			memcpy(region.view.worldFromClip,water.WorldFromClip,sizeof(region.view.worldFromClip));
			memcpy(region.view.viewport,water.Viewport,sizeof(region.view.viewport));
			memcpy(region.terrain,water.TerrainParameters,sizeof(region.terrain));
			bool found=false;
			for(const ShoreRegion &old:ShoreRegions) if(WaterShoreOverlay::SameView(old.view,region.view)
				&& old.patch.level==region.patch.level && memcmp(old.patch.xy,region.patch.xy,sizeof(old.patch.xy))==0) {found=true;break;}
			if(!found && ShoreRegions.size()<WaterShoreOverlay::MaxRegions) {
				Textures[2]->AddRef();Textures[4]->AddRef();
				region.height=std::shared_ptr<IDirect3DBaseTexture9>(Textures[2],[](IDirect3DBaseTexture9 *t){t->Release();});
				region.optical=std::shared_ptr<IDirect3DBaseTexture9>(Textures[4],[](IDirect3DBaseTexture9 *t){t->Release();});
				ShoreRegions.push_back(region);
			}
		}
	}
	++DrawsRecorded;
	if (vertex_engine != ENGINE_SHADER_NONE || pixel_engine != ENGINE_SHADER_NONE) {
		++EngineProgramDraws[EngineShader_Name((EngineShaderProgram)(vertex_engine != ENGINE_SHADER_NONE
			? vertex_engine : pixel_engine))];
	}
	return D3D_OK;
}
