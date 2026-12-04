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

// The device off Windows (decision 7): its state, bindings, scenes, presentation, shaders and draws.
// The resource and surface methods, Clear and the caps are in PosixDevice9Resources.cpp and
// PosixD3D9Caps.cpp.  See PosixDevice9.h for which file holds what and how a device without a window behaves.

#include "PosixDevice9.h"
#include "PosixD3D9Caps.h"
#include "SdlCreationLog.h"
#include "Platform/EngineShaderName.h"
#include "Platform/RendererName.h"
#include "PosixImageOps.h"
#include "PosixResources9.h"

#ifndef ZH_RENDERER_GLES_ONLY
// The destructor's teardown report reads the SDL3 GPU frame; only the Vulkan build compiles it.
#include "SdlGpuFrame.h"
#endif

#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#if defined(ZH_PLATFORM_ANDROID)
#include <android/log.h>
#define PD9_LOG(...) __android_log_print(ANDROID_LOG_INFO, "GeneralsAndroid", __VA_ARGS__)
#define PD9_ERR(...) __android_log_print(ANDROID_LOG_ERROR, "GeneralsAndroid", __VA_ARGS__)
/* AndroidMain.cpp's start-up log: the same stage lines, with the milliseconds since Play and since
   the previous stage, which is what says whether the renderer or the engine held the black screen. */
extern "C" void AndroidStartupStage(const char *stage, const char *result, const char *detail);
#define PD9_STAGE(stage, result, detail) AndroidStartupStage(stage, result, detail)
#else
#define PD9_LOG(...) fprintf(stderr, __VA_ARGS__)
#define PD9_ERR(...) fprintf(stderr, __VA_ARGS__)
#define PD9_STAGE(stage, result, detail) fprintf(stderr, "STARTUP stage=%s result=%s %s\n", stage, result, detail)
#endif

// The HUD's renderer name, set when the GPU frame is made (below, with PosixRenderer_Name).
static void Set_Renderer_Name(const char *driver);

//-------------------------------------------------------------------------------------------------
// Shaders and vertex declarations: held as given.  A3 translates them at the draw.
//-------------------------------------------------------------------------------------------------

namespace
{

/// What every shader the device makes carries besides its tokens: the name the engine registered it under
/// (Platform/EngineShaderName.h), which is what the draw reads (A3e).  Empty until it is named.
class PosixShaderName
{
public:
	std::string EngineName;
	std::vector<RenderUInt32> Tokens;	///< as CreateVertexShader or CreatePixelShader received them, end token included
};

/// The shaders alive, by the interface pointer the engine holds, so a registration can find the object
/// it names.  Each shader adds itself when made and leaves when destroyed, so an address the allocator
/// hands out again never inherits a dead shader's name.
std::mutex LiveShadersLock;
std::map<const void *, PosixShaderName *> LiveShaders;

/// A vertex or pixel shader's tokens, up to and including D3D's end token.
template <class Interface>
class PosixShader9 : public PosixRefCounted<Interface>, public PosixShaderName
{
public:
	explicit PosixShader9(const RenderUInt32 *function)
	{
		const RenderUInt32 END_TOKEN = 0x0000FFFF;
		do {
			this->Tokens.push_back(*function);
		} while (*function++ != END_TOKEN);
		std::lock_guard<std::mutex> hold(LiveShadersLock);
		LiveShaders[static_cast<Interface *>(this)] = this;
	}
	~PosixShader9() override
	{
		std::lock_guard<std::mutex> hold(LiveShadersLock);
		LiveShaders.erase(static_cast<Interface *>(this));
	}
};

class PosixVertexDeclaration9 : public PosixRefCounted<IDirect3DVertexDeclaration9>
{
public:
	explicit PosixVertexDeclaration9(const D3DVERTEXELEMENT9 *elements)
	{
		// D3DDECL_END is the element whose stream is 0xFF.
		do {
			Elements.push_back(*elements);
		} while ((elements++)->Stream != 0xFF);
	}
	std::vector<D3DVERTEXELEMENT9> Elements;
	std::vector<RenderUInt32> D3D8Tokens;	///< the engine's D3D8 declaration, when it came from one (capture v3)
};

}

//-------------------------------------------------------------------------------------------------
// Construction and teardown.
//-------------------------------------------------------------------------------------------------

PosixDevice9::PosixDevice9(PosixDirect3D9 *adapter, RenderWindow window, const D3DPRESENT_PARAMETERS &parameters) :
	Adapter(adapter),
	Gpu(NULL),
	Programs(NULL),
	Pipelines(NULL),
	Samplers(NULL),
	Mirrors(NULL),
	DrawsRecorded(0),
	PresentCount(0),
	Window(window),
	Parameters(parameters),
	BackBuffer(NULL),
	DepthSurface(NULL),
	DepthStencil(NULL),
	InScene(false),
	Indices(NULL),
	Declaration(NULL),
	DeclarationIsCurrent(false),
	FVF(0),
	VertexShader(NULL),
	PixelShader(NULL)
{
	Adapter->AddRef();

	memset(RenderTargets, 0, sizeof(RenderTargets));
	memset(RenderStates, 0, sizeof(RenderStates));
	memset(TextureStageStates, 0, sizeof(TextureStageStates));
	memset(SamplerStates, 0, sizeof(SamplerStates));
	Set_Default_States();
	// Every transform starts as the identity, as D3D9's do.
	memset(Transforms, 0, sizeof(Transforms));
	for (int index = 0; index < TRANSFORM_COUNT; ++index) {
		Transforms[index]._11 = Transforms[index]._22 = Transforms[index]._33 = Transforms[index]._44 = 1.0f;
	}
	// The viewport starts as the whole back buffer.
	Viewport.X = 0;
	Viewport.Y = 0;
	Viewport.Width = Parameters.BackBufferWidth;
	Viewport.Height = Parameters.BackBufferHeight;
	Viewport.MinZ = 0.0f;
	Viewport.MaxZ = 1.0f;
	ScissorRect.x1 = 0;
	ScissorRect.y1 = 0;
	ScissorRect.x2 = Parameters.BackBufferWidth;
	ScissorRect.y2 = Parameters.BackBufferHeight;
	memset(&Material, 0, sizeof(Material));
	memset(Lights, 0, sizeof(Lights));
	memset(LightsEnabled, 0, sizeof(LightsEnabled));
	memset(ClipPlanes, 0, sizeof(ClipPlanes));
	memset(Textures, 0, sizeof(Textures));
	memset(Streams, 0, sizeof(Streams));
	memset(StreamOffsets, 0, sizeof(StreamOffsets));
	memset(StreamStrides, 0, sizeof(StreamStrides));
	memset(VertexShaderConstants, 0, sizeof(VertexShaderConstants));
	memset(PixelShaderConstants, 0, sizeof(PixelShaderConstants));
	for (int index = 0; index < 256; ++index) {
		GammaRamp.red[index] = GammaRamp.green[index] = GammaRamp.blue[index] = (uint16_t)(index * 257);
	}
}

PosixDevice9::~PosixDevice9()
{
#ifndef ZH_RENDERER_GLES_ONLY
	Release_Post(true);
	Clear_Sun_Shadow();
#endif
	Sun.reset();
	Shore_End();
	Release_Surfaces();
	for (int index = 0; index < SAMPLER_COUNT; ++index) {
		Posix_Bind(Textures[index], (IDirect3DBaseTexture9 *)NULL);
	}
	for (int index = 0; index < STREAM_COUNT; ++index) {
		Posix_Bind(Streams[index], (IDirect3DVertexBuffer9 *)NULL);
	}
	Posix_Bind(Indices, (IDirect3DIndexBuffer9 *)NULL);
	Posix_Bind(Declaration, (IDirect3DVertexDeclaration9 *)NULL);
	Posix_Bind(VertexShader, (IDirect3DVertexShader9 *)NULL);
	Posix_Bind(PixelShader, (IDirect3DPixelShader9 *)NULL);
#ifndef ZH_RENDERER_GLES_ONLY
	// With a GPU, what the draws came to: the count, and each refusal's reason once with its count.
	if (Gpu != NULL) {
		if (Sdl_Creation_Log_Asked()) {
			Sdl_Creation_Log_Flush();
		}
		fprintf(stderr, "PosixDevice9: %u draws recorded, %u presents, %u of them to a window that was not visible, %u with"
			" no drawable\n", DrawsRecorded, PresentCount, Gpu->Presents_Not_Visible(), Gpu->Presents_Not_Shown());
		fprintf(stderr, "PosixDevice9: %u mid-frame flushes, at most %u in flight at once, %u waited for the ring (limit %u);"
			" %u of the flushes for the draw limit (%u draws)\n",
			Gpu->Flushes_Total(), Gpu->Flushes_In_Flight_Most(), Gpu->Flush_Waits(), Gpu->Flush_Limit(),
			Gpu->Draw_Limit_Flushes(), Gpu->Batch_Draw_Limit());
		for (std::map<std::string, unsigned int>::const_iterator it = DrawRefusals.begin(); it != DrawRefusals.end(); ++it) {
			fprintf(stderr, "PosixDevice9:   refused %u: %s\n", it->second, it->first.c_str());
		}
		for (std::map<std::string, unsigned int>::const_iterator it = EngineProgramDraws.begin(); it != EngineProgramDraws.end(); ++it) {
			fprintf(stderr, "PosixDevice9:   drawn with the engine's %s: %u\n", it->first.c_str(), it->second);
		}
		Capture_Report();
		Timing_Report();
	}
	// The GPU objects before the device that made them; the pipelines before their shaders.
	delete Pipelines;
	delete Samplers;
	delete Programs;
	delete Mirrors;
	delete Gpu;
#endif
	Adapter->Release();
}

std::string PosixDevice9::Backend_Details()
{
#ifdef ZH_RENDERER_GLES_ONLY
        return "native OpenGL ES renderer";
#else
        std::string details = "SDL_GPU driver: ";
        const char *driver = (Gpu != NULL && Gpu->Device() != NULL) ? SDL_GetGPUDeviceDriver(Gpu->Device()) : NULL;
        details += driver != NULL ? driver : "(none)";
        details += "\nSDL version: ";
        details += SDL_GetRevision();
        return details;
#endif
}

#ifdef ZH_RENDERER_GLES_ONLY
RenderResult PosixDevice9::Create_Gpu_Frame(bool)
{
        return D3DERR_NOTAVAILABLE;
}
void PosixDevice9::Present_Offscreen(unsigned int)
{
}
#endif

#ifdef ZH_RENDERER_GLES_ONLY
RenderResult PosixDevice9::Gpu_Clear(RenderUInt32, const D3DRECT *, RenderUInt32, D3DCOLOR, float, RenderUInt32)
{
        return D3DERR_INVALIDCALL;
}
bool PosixDevice9::Gpu_Owns(IDirect3DSurface9 *) const
{
        return false;
}
RenderResult PosixDevice9::Gpu_Download(IDirect3DSurface9 *)
{
        return D3DERR_INVALIDCALL;
}
RenderResult PosixDevice9::Gpu_Download_Front(IDirect3DSurface9 *)
{
        return D3DERR_INVALIDCALL;
}
RenderResult PosixDevice9::Gpu_StretchRect(IDirect3DSurface9 *, const RenderRect *, IDirect3DSurface9 *,
        const RenderRect *, D3DTEXTUREFILTERTYPE)
{
        return D3DERR_INVALIDCALL;
}
#endif

void PosixDevice9::Release_Surfaces()
{
	for (int index = 0; index < RENDER_TARGET_COUNT; ++index) {
		Posix_Bind(RenderTargets[index], (IDirect3DSurface9 *)NULL);
	}
	Posix_Bind(DepthStencil, (IDirect3DSurface9 *)NULL);
	Posix_Bind(BackBuffer, (IDirect3DSurface9 *)NULL);
	Posix_Bind(DepthSurface, (IDirect3DSurface9 *)NULL);
}

//-------------------------------------------------------------------------------------------------
// The device as a whole.
//-------------------------------------------------------------------------------------------------

RenderResult PosixDevice9::TestCooperativeLevel()
{
	return D3D_OK;		// never lost: there is no exclusive mode to lose
}

unsigned int PosixDevice9::GetAvailableTextureMem()
{
	return 512u * 1024u * 1024u;	// what the engine sizes its texture reduction by; memory is the host's
}

RenderResult PosixDevice9::EvictManagedResources()
{
	return D3D_OK;
}

RenderResult PosixDevice9::GetDisplayMode(unsigned int swap_chain, D3DDISPLAYMODE *mode)
{
	if (swap_chain != 0 || mode == NULL) {
		return D3DERR_INVALIDCALL;
	}
	if (Parameters.Windowed) {
		return Adapter->GetAdapterDisplayMode(0, mode);
	}
	mode->Width = Parameters.BackBufferWidth;
	mode->Height = Parameters.BackBufferHeight;
	mode->RefreshRate = Parameters.FullScreen_RefreshRateInHz;
	mode->Format = Parameters.BackBufferFormat;
	return D3D_OK;
}

// The hardware cursor is C3's (W3DMouse), and it does not go through the device off Windows.
RenderResult PosixDevice9::SetCursorProperties(unsigned int, unsigned int, IDirect3DSurface9 *)
{
	return D3D_OK;
}

void PosixDevice9::SetCursorPosition(int, int, RenderUInt32)
{
}

int PosixDevice9::ShowCursor(int)
{
	return 0;
}

RenderResult PosixDevice9::CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *, IDirect3DSwapChain9 **swap_chain)
{
	if (swap_chain != NULL) {
		*swap_chain = NULL;
	}
	return D3DERR_NOTAVAILABLE;	// the engine makes none
}

#ifdef ZH_RENDERER_GLES_ONLY
RenderResult PosixDevice9::Reset(D3DPRESENT_PARAMETERS *)
{
        return D3DERR_NOTAVAILABLE;
}
#endif

#ifdef ZH_RENDERER_GLES_ONLY
RenderResult PosixDevice9::Present(const RenderRect *, const RenderRect *, RenderWindow, const void *)
{
        return D3DERR_NOTAVAILABLE;
}
#endif


void PosixDevice9::SetGammaRamp(unsigned int, RenderUInt32, const D3DGAMMARAMP *ramp)
{
	if (ramp != NULL) {
		GammaRamp = *ramp;	// kept for A3, which applies it to what it presents
	}
}

//-------------------------------------------------------------------------------------------------
// Scenes and state.
//-------------------------------------------------------------------------------------------------

RenderResult PosixDevice9::BeginScene()
{
	if (InScene) {
		return D3DERR_INVALIDCALL;
	}
	InScene = true;
	return D3D_OK;
}

RenderResult PosixDevice9::EndScene()
{
	if (!InScene) {
		return D3DERR_INVALIDCALL;
	}
	InScene = false;
	return D3D_OK;
}

RenderResult PosixDevice9::SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX *matrix)
{
	if ((unsigned int)state >= TRANSFORM_COUNT || matrix == NULL) {
		return D3DERR_INVALIDCALL;
	}
	Transforms[state] = *matrix;
	return D3D_OK;
}

RenderResult PosixDevice9::GetTransform(D3DTRANSFORMSTATETYPE state, D3DMATRIX *matrix)
{
	if ((unsigned int)state >= TRANSFORM_COUNT || matrix == NULL) {
		return D3DERR_INVALIDCALL;
	}
	*matrix = Transforms[state];
	return D3D_OK;
}

RenderResult PosixDevice9::SetViewport(const D3DVIEWPORT9 *viewport)
{
	if (viewport == NULL) {
		return D3DERR_INVALIDCALL;
	}
	Viewport = *viewport;
	return D3D_OK;
}

RenderResult PosixDevice9::GetViewport(D3DVIEWPORT9 *viewport)
{
	if (viewport == NULL) {
		return D3DERR_INVALIDCALL;
	}
	*viewport = Viewport;
	return D3D_OK;
}

RenderResult PosixDevice9::SetScissorRect(const D3DRECT *rect)
{
	if (rect == NULL) {
		return D3DERR_INVALIDCALL;
	}
	ScissorRect = *rect;
	return D3D_OK;
}

RenderResult PosixDevice9::GetScissorRect(D3DRECT *rect)
{
	if (rect == NULL) {
		return D3DERR_INVALIDCALL;
	}
	*rect = ScissorRect;
	return D3D_OK;
}

RenderResult PosixDevice9::SetMaterial(const D3DMATERIAL9 *material)
{
	if (material == NULL) {
		return D3DERR_INVALIDCALL;
	}
	Material = *material;
	return D3D_OK;
}

RenderResult PosixDevice9::SetLight(RenderUInt32 index, const D3DLIGHT9 *light)
{
	if (index >= LIGHT_COUNT || light == NULL) {
		return D3DERR_INVALIDCALL;
	}
	Lights[index] = *light;
	return D3D_OK;
}

RenderResult PosixDevice9::LightEnable(RenderUInt32 index, int enable)
{
	if (index >= LIGHT_COUNT) {
		return D3DERR_INVALIDCALL;
	}
	LightsEnabled[index] = enable != 0;
	return D3D_OK;
}

RenderResult PosixDevice9::SetClipPlane(RenderUInt32 index, const float *plane)
{
	if (index >= CLIP_PLANE_COUNT || plane == NULL) {
		return D3DERR_INVALIDCALL;
	}
	memcpy(ClipPlanes[index], plane, sizeof(ClipPlanes[index]));
	return D3D_OK;
}

RenderResult PosixDevice9::SetRenderState(D3DRENDERSTATETYPE state, RenderUInt32 value)
{
	if ((unsigned int)state >= RENDER_STATE_COUNT) {
		return D3DERR_INVALIDCALL;
	}
	RenderStates[state] = value;
	return D3D_OK;
}

RenderResult PosixDevice9::GetRenderState(D3DRENDERSTATETYPE state, RenderUInt32 *value)
{
	if ((unsigned int)state >= RENDER_STATE_COUNT || value == NULL) {
		return D3DERR_INVALIDCALL;
	}
	*value = RenderStates[state];
	return D3D_OK;
}

RenderResult PosixDevice9::GetTexture(RenderUInt32 stage, IDirect3DBaseTexture9 **texture)
{
	if (stage >= SAMPLER_COUNT) {
		return D3DERR_INVALIDCALL;
	}
	return Posix_Hand_Out(Textures[stage], texture);
}

RenderResult PosixDevice9::SetTexture(RenderUInt32 stage, IDirect3DBaseTexture9 *texture)
{
	if (stage >= SAMPLER_COUNT) {
		return D3DERR_INVALIDCALL;
	}
	Posix_Bind(Textures[stage], texture);
	return D3D_OK;
}

RenderResult PosixDevice9::GetTextureStageState(RenderUInt32 stage, D3DTEXTURESTAGESTATETYPE type, RenderUInt32 *value)
{
	if (stage >= TEXTURE_STAGE_COUNT || (unsigned int)type >= TEXTURE_STAGE_STATE_COUNT || value == NULL) {
		return D3DERR_INVALIDCALL;
	}
	*value = TextureStageStates[stage][type];
	return D3D_OK;
}

RenderResult PosixDevice9::SetTextureStageState(RenderUInt32 stage, D3DTEXTURESTAGESTATETYPE type, RenderUInt32 value)
{
	if (stage >= TEXTURE_STAGE_COUNT || (unsigned int)type >= TEXTURE_STAGE_STATE_COUNT) {
		return D3DERR_INVALIDCALL;
	}
	TextureStageStates[stage][type] = value;
	return D3D_OK;
}

RenderResult PosixDevice9::SetSamplerState(RenderUInt32 sampler, D3DSAMPLERSTATETYPE type, RenderUInt32 value)
{
	if (sampler >= SAMPLER_COUNT || (unsigned int)type >= SAMPLER_STATE_COUNT) {
		return D3DERR_INVALIDCALL;
	}
	SamplerStates[sampler][type] = value;
	return D3D_OK;
}

RenderResult PosixDevice9::ValidateDevice(RenderUInt32 *passes)
{
	if (passes != NULL) {
		*passes = 1;
	}
	return D3D_OK;
}

RenderResult PosixDevice9::SetSoftwareVertexProcessing(int)
{
	return D3D_OK;
}

//-------------------------------------------------------------------------------------------------
// Draws.
//-------------------------------------------------------------------------------------------------

RenderResult PosixDevice9::Draw_Unavailable(const char *what)
{
	if (SunActive) SunFailed = true;
	// -headless: Windows draws into a hidden window nobody sees, so succeeding and drawing nothing is
	// the same effect (decision 8's refinement, 2026-09-26).
	if (Window == NULL) {
		return D3D_OK;
	}
	static bool said = false;
	if (!said) {
		said = true;
		fprintf(stderr, "PosixDevice9::%s: there is no draw into a window until the SDL3 GPU draw (A3); refused\n", what);
	}
	return D3DERR_INVALIDCALL;
}

RenderResult PosixDevice9::ProcessVertices(unsigned int, unsigned int, unsigned int, IDirect3DVertexBuffer9 *,
	IDirect3DVertexDeclaration9 *, RenderUInt32)
{
	return Draw_Unavailable("ProcessVertices");
}

//-------------------------------------------------------------------------------------------------
// Vertex input and shaders.
//-------------------------------------------------------------------------------------------------

RenderResult PosixDevice9::CreateVertexDeclaration(const D3DVERTEXELEMENT9 *elements, IDirect3DVertexDeclaration9 **declaration)
{
	if (elements == NULL || declaration == NULL) {
		return D3DERR_INVALIDCALL;
	}
	*declaration = new PosixVertexDeclaration9(elements);
	return D3D_OK;
}

RenderResult PosixDevice9::SetVertexDeclaration(IDirect3DVertexDeclaration9 *declaration)
{
	Posix_Bind(Declaration, declaration);
	DeclarationIsCurrent = declaration != NULL;
	return D3D_OK;
}

RenderResult PosixDevice9::SetFVF(RenderUInt32 fvf)
{
	FVF = fvf;
	DeclarationIsCurrent = false;
	return D3D_OK;
}

void PosixDevice_Keep_D3D8_Declaration(void *declaration, const unsigned int *d3d8_tokens)
{
	if (declaration == NULL || d3d8_tokens == NULL) {
		return;
	}
	PosixVertexDeclaration9 *ours = static_cast<PosixVertexDeclaration9 *>(static_cast<IDirect3DVertexDeclaration9 *>(declaration));
	ours->D3D8Tokens.clear();
	const RenderUInt32 D3DVSD_END_TOKEN = 0xFFFFFFFF;
	do {
		ours->D3D8Tokens.push_back(*d3d8_tokens);
	} while (*d3d8_tokens++ != D3DVSD_END_TOKEN);
}

void PosixDevice9::Declaration_D3D8_Tokens_Of(IDirect3DVertexDeclaration9 *declaration, std::vector<RenderUInt32> &tokens)
{
	tokens.clear();
	if (declaration != NULL) {
		tokens = static_cast<PosixVertexDeclaration9 *>(declaration)->D3D8Tokens;
	}
}

void PosixDevice_Name_Shader(const void *shader, const char *name)
{
	std::lock_guard<std::mutex> hold(LiveShadersLock);
	std::map<const void *, PosixShaderName *>::iterator found = LiveShaders.find(shader);
	if (found != LiveShaders.end() && name != NULL) {
		found->second->EngineName = name;
	}
}

bool PosixDevice9::Shader_Tokens_Of(const void *shader, std::vector<RenderUInt32> &tokens)
{
	std::lock_guard<std::mutex> hold(LiveShadersLock);
	std::map<const void *, PosixShaderName *>::const_iterator found = LiveShaders.find(shader);
	if (found == LiveShaders.end()) {
		return false;
	}
	tokens = found->second->Tokens;
	return true;
}

void PosixDevice9::Declaration_Elements_Of(IDirect3DVertexDeclaration9 *declaration, std::vector<D3DVERTEXELEMENT9> &elements)
{
	elements.clear();
	if (declaration != NULL) {
		const std::vector<D3DVERTEXELEMENT9> &all = static_cast<PosixVertexDeclaration9 *>(declaration)->Elements;
		elements.assign(all.begin(), all.end() - 1);	// without D3DDECL_END
	}
}

std::string PosixDevice9::Engine_Name_Of(const void *shader)
{
	std::lock_guard<std::mutex> hold(LiveShadersLock);
	std::map<const void *, PosixShaderName *>::const_iterator found = LiveShaders.find(shader);
	return found != LiveShaders.end() ? found->second->EngineName : std::string();
}

RenderResult PosixDevice9::CreateVertexShader(const RenderUInt32 *function, IDirect3DVertexShader9 **shader)
{
	if (function == NULL || shader == NULL) {
		return D3DERR_INVALIDCALL;
	}
	*shader = new PosixShader9<IDirect3DVertexShader9>(function);
	return D3D_OK;
}

RenderResult PosixDevice9::SetVertexShader(IDirect3DVertexShader9 *shader)
{
	Posix_Bind(VertexShader, shader);
	return D3D_OK;
}

RenderResult PosixDevice9::GetVertexShader(IDirect3DVertexShader9 **shader)
{
	return Posix_Hand_Out(VertexShader, shader);
}

RenderResult PosixDevice9::SetVertexShaderConstantF(unsigned int start, const float *data, unsigned int count)
{
	if (data == NULL || start > VERTEX_SHADER_CONSTANT_COUNT || count > VERTEX_SHADER_CONSTANT_COUNT - start) {
		return D3DERR_INVALIDCALL;
	}
	memcpy(VertexShaderConstants[start], data, count * sizeof(VertexShaderConstants[0]));
	return D3D_OK;
}

RenderResult PosixDevice9::SetStreamSource(unsigned int stream, IDirect3DVertexBuffer9 *buffer, unsigned int offset,
	unsigned int stride)
{
	if (stream >= STREAM_COUNT) {
		return D3DERR_INVALIDCALL;
	}
	Posix_Bind(Streams[stream], buffer);
	StreamOffsets[stream] = offset;
	StreamStrides[stream] = stride;
	return D3D_OK;
}

RenderResult PosixDevice9::SetIndices(IDirect3DIndexBuffer9 *buffer)
{
	Posix_Bind(Indices, buffer);
	return D3D_OK;
}

RenderResult PosixDevice9::GetIndices(IDirect3DIndexBuffer9 **buffer)
{
	return Posix_Hand_Out(Indices, buffer);
}

RenderResult PosixDevice9::CreatePixelShader(const RenderUInt32 *function, IDirect3DPixelShader9 **shader)
{
	if (function == NULL || shader == NULL) {
		return D3DERR_INVALIDCALL;
	}
	*shader = new PosixShader9<IDirect3DPixelShader9>(function);
	return D3D_OK;
}

RenderResult PosixDevice9::SetPixelShader(IDirect3DPixelShader9 *shader)
{
	Posix_Bind(PixelShader, shader);
	return D3D_OK;
}

RenderResult PosixDevice9::GetPixelShader(IDirect3DPixelShader9 **shader)
{
	return Posix_Hand_Out(PixelShader, shader);
}

RenderResult PosixDevice9::SetPixelShaderConstantF(unsigned int start, const float *data, unsigned int count)
{
	if (data == NULL || start > PIXEL_SHADER_CONSTANT_COUNT || count > PIXEL_SHADER_CONSTANT_COUNT - start) {
		return D3DERR_INVALIDCALL;
	}
	memcpy(PixelShaderConstants[start], data, count * sizeof(PixelShaderConstants[0]));
	return D3D_OK;
}

bool PosixWaterGpuAvailable(IDirect3DDevice9 *device)
{
	return device && static_cast<PosixDevice9 *>(device)->Get_Gpu();
}
