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


// Helpers shared with the neutral draw code.

#include "SdlGpuFrame.h"
#include "SdlPipelineCache.h"
#include "SdlProgramCache.h"
#include "SdlResourceMirror.h"
RenderResult PosixDevice9::Create_Gpu_Frame(bool offscreen)
{
	if (Gpu != NULL || (Window == NULL && !offscreen)) {
		return D3D_OK;		// -headless: no GPU device at all
	}
	std::string error;
	{
		char detail[96];
		snprintf(detail, sizeof(detail), "window=%p %ux%u", (void *)Window, Parameters.BackBufferWidth, Parameters.BackBufferHeight);
		PD9_STAGE("GPU_FRAME", "pending", detail);
	}
	Gpu = SdlGpuFrame::Create(Window, Parameters.BackBufferWidth, Parameters.BackBufferHeight, error);
	if (Gpu == NULL) {
		PD9_STAGE("GPU_FRAME", "failed", error.c_str());
		return D3DERR_NOTAVAILABLE;
	}
	if (!Gpu->Configure_Presentation(Parameters.PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE)) {
		PD9_STAGE("SWAPCHAIN", "failed", SDL_GetError());
		delete Gpu;
		Gpu = NULL;
		return D3DERR_NOTAVAILABLE;
	}
	Set_Renderer_Name(SDL_GetGPUDeviceDriver(Gpu->Device()));
	Programs = new SdlProgramCache(Gpu->Device());
	Pipelines = new SdlPipelineCache(Gpu->Device());
	Pipelines->Describe_Shader = [this](const SDL_GPUShader *shader) { return Programs->Key_Of(shader); };
	Samplers = new SdlSamplerCache(Gpu->Device());
	Mirrors = new SdlResourceMirrors(Gpu);
	PD9_STAGE("SHADER_PIPELINE", "ok", SDL_GetGPUDeviceDriver(Gpu->Device()));
	PD9_STAGE("GPU_FRAME", "ok", "the renderer is ready; no frame has been drawn yet");
	return D3D_OK;
}

void PosixDevice9::Present_Offscreen(unsigned int hz)
{
	if (Gpu != NULL) {
		Gpu->Set_Offscreen_Presents(hz);
		const bool paced = hz > 0 && hz <= 1000;
		fprintf(stderr, "PosixDevice9: offscreen, %ux%u, %s\n", Gpu->Width(), Gpu->Height(), paced ? "paced" : "unpaced");
		if (paced) {
			fprintf(stderr, "PosixDevice9:   at %u frames a second\n", hz);
		} else if (hz > 1000) {
			fprintf(stderr, "PosixDevice9:   ZH_OFFSCREEN_HZ %u is out of range (1 to 1000)\n", hz);
		}
	}
}

RenderResult PosixDevice9::Gpu_Clear(RenderUInt32 count, const D3DRECT *rects, RenderUInt32 flags, D3DCOLOR color,
	float z, RenderUInt32 stencil)
{
	if (Gpu == NULL) {
		return D3DERR_INVALIDCALL;
	}
	// The current target (A3d): the back buffer or a render target's GPU texture.
	std::string refusal;
	SdlTarget target;
	if (!Resolve_Target(target, refusal)) {
		static bool said = false;
		if (!said) {
			said = true;
			fprintf(stderr, "PosixDevice9::Clear: %s; refused\n", refusal.c_str());
		}
		return D3DERR_INVALIDCALL;
	}
	Gpu->Set_Target(target);
	const bool colour = (flags & D3DCLEAR_TARGET) != 0;
	const bool depth = (flags & D3DCLEAR_ZBUFFER) != 0;
	const bool stencil_too = (flags & D3DCLEAR_STENCIL) != 0;
	// D3D9 clears each rectangle cut to the viewport, or the viewport itself when there are none.  What
	// covers the whole target is the next pass's load operation; anything less is a clear draw.
	const int target_width = (int)target.Width;
	const int target_height = (int)target.Height;
	const RenderUInt32 passes = (count == 0 || rects == NULL) ? 1 : count;
	for (RenderUInt32 index = 0; index < passes; ++index) {
		int left = (int)Viewport.X, top = (int)Viewport.Y;
		int right = left + (int)Viewport.Width, bottom = top + (int)Viewport.Height;
		if (count != 0 && rects != NULL) {
			if (rects[index].x1 > left) left = rects[index].x1;
			if (rects[index].y1 > top) top = rects[index].y1;
			if (rects[index].x2 < right) right = rects[index].x2;
			if (rects[index].y2 < bottom) bottom = rects[index].y2;
		}
		if (left < 0) left = 0;
		if (top < 0) top = 0;
		if (right > target_width) right = target_width;
		if (bottom > target_height) bottom = target_height;
		if (right <= left || bottom <= top) {
			continue;
		}
		if (left == 0 && top == 0 && right == target_width && bottom == target_height) {
			Gpu->Clear_Back_Buffer(colour, depth, stencil_too, color, z, stencil);
		}
		else {
			Gpu->Clear_Rect(left, top, right - left, bottom - top, colour, depth, stencil_too, color, z, stencil);
		}
	}
	return D3D_OK;
}

// ---- The HUD's renderer name (Platform/RendererName.h): the SDL3 backend drawing, or "Headless".

static char16_t RendererName[32] = u"Headless";

const char16_t *PosixRenderer_Name(void)
{
	return RendererName;
}

// "Metal arm64", "Vulkan x64": the SDL3 GPU driver's name, capitalised as its API spells it, and the
// architecture as Windows' "DX11 x64" carries its own.
static void Set_Renderer_Name(const char *driver)
{
	const char *api = driver;
	if (strcmp(driver, "metal") == 0) api = "Metal";
	else if (strcmp(driver, "vulkan") == 0) api = "Vulkan";
#if defined(__aarch64__) || defined(__arm64__)
	const char *arch = " arm64";
#elif defined(__x86_64__)
	const char *arch = " x64";
#else
	const char *arch = "";
#endif
	char name[32];
	snprintf(name, sizeof(name), "%s%s", api, arch);
	size_t i = 0;
	for (; name[i] != '\0' && i + 1 < sizeof(RendererName) / sizeof(RendererName[0]); ++i) {
		RendererName[i] = (char16_t)(unsigned char)name[i];
	}
	RendererName[i] = 0;
}

// ---- The render-target seam (A3d).  See PosixDevice9.h.

bool PosixDevice9::Gpu_Owns(IDirect3DSurface9 *surface) const
{
	if (Gpu == NULL || surface == NULL) {
		return false;
	}
	if (surface == BackBuffer || surface == DepthSurface) {
		return true;
	}
	D3DSURFACE_DESC desc;
	return surface->GetDesc(&desc) == D3D_OK && (desc.Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) != 0;
}

RenderResult PosixDevice9::Gpu_Download(IDirect3DSurface9 *surface)
{
	if (!Gpu_Owns(surface) || surface == DepthSurface) {
		return D3DERR_INVALIDCALL;
	}
	D3DSURFACE_DESC desc;
	surface->GetDesc(&desc);
	if ((desc.Usage & D3DUSAGE_DEPTHSTENCIL) != 0) {
		return D3DERR_INVALIDCALL;		// nothing in the engine reads depth back
	}
	// Nothing has drawn into a render target that has no GPU copy yet: its CPU image is the current one.
	if (surface != BackBuffer) {
		IDirect3DTexture9 *container = NULL;
		const void *owner = surface;
		if (surface->GetContainer(IID_IDirect3DTexture9, (void **)&container) == D3D_OK && container != NULL) {
			owner = container;
			container->Release();
		}
		if (!Mirrors->Has_Copy(owner)) {
			return D3D_OK;
		}
	}
	std::string refusal;
	SDL_GPUTexture *texture = Gpu_Texture_Of(surface, refusal);
	std::vector<uint8_t> bgra;
	if (texture == NULL || !Gpu->Read_Back(texture, desc.Width, desc.Height, bgra)) {
		return D3DERR_DRIVERINTERNALERROR;
	}
	PosixImage &image = static_cast<PosixSurface9 *>(surface)->image();
	return posixWriteFromBgra(image, &bgra[0], desc.Width, desc.Height) ? D3D_OK : D3DERR_INVALIDCALL;
}

RenderResult PosixDevice9::Gpu_Download_Front(IDirect3DSurface9 *dest)
{
	if (Gpu == NULL || dest == NULL) {
		return D3DERR_INVALIDCALL;
	}
	std::vector<uint8_t> presented;
	const unsigned int width = Gpu->Width(), height = Gpu->Height();
	if (!Gpu->Read_Back(Gpu->Front_Copy(), width, height, presented)) {
		return D3DERR_DRIVERINTERNALERROR;
	}
	// Windowed, D3D9's front buffer is the display's size and the window is a part of it.  The presented
	// picture goes at the top left, and the rest is black.
	D3DSURFACE_DESC desc;
	dest->GetDesc(&desc);
	std::vector<uint8_t> bgra((size_t)desc.Width * desc.Height * 4, 0);
	for (size_t i = 3; i < bgra.size(); i += 4) {
		bgra[i] = 0xFF;
	}
	const unsigned int rows = height < desc.Height ? height : desc.Height;
	const unsigned int columns = width < desc.Width ? width : desc.Width;
	for (unsigned int y = 0; y < rows; ++y) {
		memcpy(&bgra[(size_t)y * desc.Width * 4], &presented[(size_t)y * width * 4], (size_t)columns * 4);
	}
	PosixImage &image = static_cast<PosixSurface9 *>(dest)->image();
	return posixWriteFromBgra(image, &bgra[0], desc.Width, desc.Height) ? D3D_OK : D3DERR_INVALIDCALL;
}

RenderResult PosixDevice9::Gpu_StretchRect(IDirect3DSurface9 *source, const RenderRect *source_rect, IDirect3DSurface9 *dest,
	const RenderRect *dest_rect, D3DTEXTUREFILTERTYPE filter)
{
	if (!Gpu_Owns(source) || !Gpu_Owns(dest)) {
		return D3DERR_INVALIDCALL;
	}
	D3DSURFACE_DESC source_desc, dest_desc;
	source->GetDesc(&source_desc);
	dest->GetDesc(&dest_desc);
	if ((source_desc.Usage & D3DUSAGE_DEPTHSTENCIL) != 0 || (dest_desc.Usage & D3DUSAGE_DEPTHSTENCIL) != 0
		|| source == DepthSurface || dest == DepthSurface) {
		return D3DERR_INVALIDCALL;		// no depth copies: nothing in the engine makes one
	}
	std::string refusal;
	SDL_GPUTexture *from = Gpu_Texture_Of(source, refusal);
	SDL_GPUTexture *to = from != NULL ? Gpu_Texture_Of(dest, refusal) : NULL;
	if (to == NULL) {
		fprintf(stderr, "PosixDevice9::StretchRect: %s\n", refusal.c_str());
		return D3DERR_INVALIDCALL;
	}
	int32_t from_rect[4] = { 0, 0, (int32_t)source_desc.Width, (int32_t)source_desc.Height };
	int32_t to_rect[4] = { 0, 0, (int32_t)dest_desc.Width, (int32_t)dest_desc.Height };
	if (source_rect != NULL) {
		from_rect[0] = source_rect->left; from_rect[1] = source_rect->top;
		from_rect[2] = source_rect->right - source_rect->left; from_rect[3] = source_rect->bottom - source_rect->top;
	}
	if (dest_rect != NULL) {
		to_rect[0] = dest_rect->left; to_rect[1] = dest_rect->top;
		to_rect[2] = dest_rect->right - dest_rect->left; to_rect[3] = dest_rect->bottom - dest_rect->top;
	}
	if (from_rect[2] <= 0 || from_rect[3] <= 0 || to_rect[2] <= 0 || to_rect[3] <= 0) {
		return D3DERR_INVALIDCALL;
	}
	Gpu->Record_Blit(from, from_rect, to, to_rect, filter == D3DTEXF_LINEAR);
	return D3D_OK;
}

RenderResult PosixDevice9::Reset(D3DPRESENT_PARAMETERS *parameters)
{
	if (parameters == NULL || parameters->BackBufferWidth == 0 || parameters->BackBufferHeight == 0) {
		return D3DERR_INVALIDCALL;
	}
	// Stage the CPU surfaces too: once the GPU attachments change, committing the reset cannot fail.
	const D3DFORMAT format = parameters->BackBufferFormat == D3DFMT_UNKNOWN
		? D3DFMT_X8R8G8B8 : parameters->BackBufferFormat;
	if (!posixFormatSupported(D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, format)
		|| (parameters->EnableAutoDepthStencil && !posixFormatSupported(D3DUSAGE_DEPTHSTENCIL,
			D3DRTYPE_SURFACE, parameters->AutoDepthStencilFormat))) {
		return D3DERR_INVALIDCALL;
	}
	PosixSurface9 *back = PosixSurface9::createStandalone(parameters->BackBufferWidth,
		parameters->BackBufferHeight, format, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT,
		parameters->MultiSampleType, parameters->MultiSampleQuality);
	if (!back) return D3DERR_OUTOFVIDEOMEMORY;
	PosixSurface9 *depth = NULL;
	if (parameters->EnableAutoDepthStencil) {
		depth = PosixSurface9::createStandalone(parameters->BackBufferWidth, parameters->BackBufferHeight,
			parameters->AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT,
			parameters->MultiSampleType, parameters->MultiSampleQuality);
		if (!depth) {
			back->Release();
			return D3DERR_OUTOFVIDEOMEMORY;
		}
	}
	SdlGpuFrame::ResizeFailure failure = SdlGpuFrame::RESIZE_NONE;
	const bool previous_presentation_ready = Gpu == NULL || Gpu->Presentation_Ready();
	const bool previous_vsync = Gpu != NULL && Gpu->Using_VSync();
	if (Gpu != NULL && !Gpu->Configure_Presentation(parameters->PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE)) {
		back->Release();
		if (depth) depth->Release();
		return D3DERR_DEVICELOST;
	}
	// Restore an active capture before Resize can retire the scene attachments it restores to.
	bool capture_submitted = true;
	if (SunActive) End_Sun_Shadow(&capture_submitted);
	Finish_Post(true);
	if (!capture_submitted || (Gpu != NULL && !Gpu->Resize(parameters->BackBufferWidth,
		parameters->BackBufferHeight, &failure))) {
		const bool presentation_restored = previous_presentation_ready && (Gpu == NULL
			|| (Gpu->Configure_Presentation(previous_vsync) && Gpu->Presentation_Ready()
				&& Gpu->Using_VSync() == previous_vsync));
		if (!presentation_restored)
			fprintf(stderr, "PosixDevice9: cannot restore presentation after failed reset: %s\n", SDL_GetError());
		back->Release();
		if (depth) depth->Release();
		return !capture_submitted || !presentation_restored || failure == SdlGpuFrame::RESIZE_FLUSH_FAILED
			? D3DERR_DEVICELOST : D3DERR_OUTOFVIDEOMEMORY;
	}
	Release_Post();
	Shore_End();
	Clear_Sun_Shadow();
	Sun.reset();
	// A failed flush must never drop these bindings: a standalone target can have no other owner,
	// while the retained batch still references its mirror. Resize has now submitted that batch.
	Release_Surfaces();
	Parameters = *parameters;
	if (Parameters.hDeviceWindow != NULL) {
		Window = Parameters.hDeviceWindow;
	}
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
	BackBuffer = back;
	Posix_Bind(RenderTargets[0], BackBuffer);
	DepthSurface = depth;
	Posix_Bind(DepthStencil, DepthSurface);
	return D3D_OK;
}

RenderResult PosixDevice9::Present(const RenderRect *, const RenderRect *, RenderWindow, const void *)
{
	// With no window there is nothing to present to.  With one, the back buffer goes to it through the
	// gamma ramp (SdlGpuFrame::Present); D3DGAMMARAMP is the three 256-entry ramps, red, green, blue.
	if (Gpu == NULL) {
		return D3D_OK;
	}
	static_assert(offsetof(D3DGAMMARAMP, green) == 512 && offsetof(D3DGAMMARAMP, blue) == 1024,
		"D3DGAMMARAMP is the three ramps back to back, as SdlGpuFrame::Present reads it");
	++PresentCount;
	Dump_Frame_If_Asked();
	if (Sdl_Creation_Log_Asked()) {
		// Every frame over 50 ms, beside the creation log's lines, to line them up.
		static double last_present = 0.0;
		const double now = Sdl_Now_Ms();
		if (last_present != 0.0 && now - last_present > 50.0) {
			char line[160];
			snprintf(line, sizeof(line), "PosixDevice9 create: t %10.1f ms  LONG FRAME %8.2f ms  (present %u, %u draws recorded so far)",
				last_present, now - last_present, PresentCount, DrawsRecorded);
			Sdl_Creation_Log_Line(line);
		}
		last_present = now;
		// The frame's lines, written here outside the draws and the present that are timed.
		Sdl_Creation_Log_Flush();
	}
	const bool timing = Timing_Is_Asked();
	const Uint64 present_start = timing ? SDL_GetTicksNS() : 0;
	const bool presented = Gpu->Present(reinterpret_cast<const uint16_t (*)[256]>(&GammaRamp));
	if (timing) {
		Timing_Present((double)(SDL_GetTicksNS() - present_start) / 1.0e6, DrawsRecorded - TimingDrawsAtPresent);
		TimingDrawsAtPresent = DrawsRecorded;
		Timing_Frame_Start();
	}
	if (!presented) {
		static bool said = false;
		if (!said) {
			said = true;
			fprintf(stderr, "PosixDevice9::Present: the GPU refused the frame\n");
		}
		return D3DERR_DRIVERINTERNALERROR;
	}
	return D3D_OK;
}

// A development aid until A3d's capture: ZH_GPU_DUMP_FRAMES="100,300" writes those presents' back
// buffers to ZH_GPU_DUMP_DIR (default the working directory) as frame_<n>.ppm, before the gamma ramp.
void PosixDevice9::Dump_Frame_If_Asked()
{
	const char *frames = getenv("ZH_GPU_DUMP_FRAMES");
	if (frames == NULL) {
		return;
	}
	bool wanted = false;
	for (const char *p = frames; *p != '\0' && !wanted; ) {
		char *end = NULL;
		const unsigned long frame = strtoul(p, &end, 10);
		if (end == p) break;
		wanted = frame == PresentCount;
		p = (*end == ',') ? end + 1 : end;
	}
	if (!wanted) {
		return;
	}
	std::vector<uint8_t> bgra;
	const unsigned int width = Gpu->Width(), height = Gpu->Height();
	if (!Gpu->Read_Back(Gpu->Back_Buffer(), width, height, bgra)) {
		fprintf(stderr, "PosixDevice9: frame %u could not be read back\n", PresentCount);
		return;
	}
	const char *dir = getenv("ZH_GPU_DUMP_DIR");
	char path[1024];
	snprintf(path, sizeof(path), "%s/frame_%u.ppm", dir != NULL ? dir : ".", PresentCount);
	FILE *file = fopen(path, "wb");
	if (file == NULL) {
		return;
	}
	fprintf(file, "P6\n%u %u\n255\n", width, height);
	for (size_t i = 0; i < bgra.size(); i += 4) {
		const uint8_t rgb[3] = { bgra[i + 2], bgra[i + 1], bgra[i] };
		fwrite(rgb, 1, 3, file);
	}
	fclose(file);
	fprintf(stderr, "PosixDevice9: frame %u written to %s\n", PresentCount, path);
}
