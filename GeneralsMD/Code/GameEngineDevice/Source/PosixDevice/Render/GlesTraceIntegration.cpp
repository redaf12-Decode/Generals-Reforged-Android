// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#include "GlesTraceIntegration.h"
#include "GlesTraceSession.h"
#include "GlesTraceTypes.h"
#include "GlesTraceJson.h"

#include "GlesDevice9.h"
#include "GlesResources.h"
#include "GlesShaders.h"
#include "GlesState.h"
#include "GlesContext.h"
#include "GlesApi.h"
#include "PosixResources9.h"

#include <SDL3/SDL.h>
#include <sstream>
#include <iomanip>

// Hooks take the context a caller has, which is not always context a hook needs.
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif

namespace GlesTrace
{

// Friends of GlesDevice9 and GlesState: the trace reads device and cache state the public
// interface does not expose, and keeping that access here stops the classes from growing
// tracing-shaped getters.
struct DeviceAccess
{
    static unsigned FrameWidth(const GlesDevice9 &d) { return d.FrameWidth; }
    static unsigned FrameHeight(const GlesDevice9 &d) { return d.FrameHeight; }
    static unsigned Draws(const GlesDevice9 &d) { return d.Draws; }
    static GLuint FrameBackTarget(const GlesDevice9 &d) { return d.FrameBackTarget; }
    static const D3DVIEWPORT9 &Viewport(const GlesDevice9 &d) { return d.Viewport; }
    static RenderUInt32 RenderState(const GlesDevice9 &d, unsigned index) { return d.RenderStates[index]; }
    static std::string MilestoneCounters(const GlesDevice9 &d) { return d.Milestones.Counters(); }
};

struct StateAccess
{
    static void FillSnapshot(const GlesState &state, GlesTraceStateEvent &event);
};

GlesTraceEventHeader MakeHeader(const char *eventType)
{
    GlesTraceEventHeader header;
    header.session_id = G_GlesTraceSession ? G_GlesTraceSession->SessionId() : "no_session";
    header.scene_id = G_GlesTraceSession ? G_GlesTraceSession->ActiveSceneId() : 0;
    header.scene_generation = G_GlesTraceSession ? G_GlesTraceSession->CurrentSceneGeneration() : 0;
    header.frame_id = G_GlesTraceSession ? G_GlesTraceSession->CurrentFrameId() : 0;
    header.thread_id = GlesTrace_ThreadIdHash();
    header.timestamp_ns = GlesTrace_NowNs();
    header.event_type = eventType;
    return header;
}

bool Init(const GlesContext &context)
{
    if (!GlesTrace_IsActive()) {
        return false;
    }

    // Get app internal storage directory
    const char *baseDir = SDL_GetPrefPath("com.ports.zerohourreforged", "GeneralsReforged");
    if (!baseDir) {
        return false;
    }

    G_GlesTraceSession = new GlesTraceSession(GlesTrace_GetSession()->GetConfig());
    bool ok = G_GlesTraceSession->Initialize(baseDir, context);
    SDL_free((void*)baseDir);
    return ok;
}

void Shutdown(const GlesTraceSessionSummary &summary)
{
    if (G_GlesTraceSession) {
        G_GlesTraceSession->Finalize(summary);
        delete G_GlesTraceSession;
        G_GlesTraceSession = nullptr;
    }
}

void OnSceneBegin(GlesDevice9 *device, const char *sceneName, const char *sceneSource)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceSceneEvent event;
    event.header = MakeHeader("scene_begin");
    event.scene_event_type = GlesTraceSceneEventType::CREATED;
    event.scene_name = sceneName ? sceneName : "unknown";
    event.scene_source = sceneSource ? sceneSource : "";
    event.name_unknown = (sceneName == nullptr || sceneName[0] == '\0');
    if (event.name_unknown) {
        event.scene_identifier = "scene_" + std::to_string(event.header.scene_id);
    }

    // Get camera matrices from device
    // These would come from the device's transform state
    // For now, leave as defaults - will be filled when we integrate with device

    G_GlesTraceSession->WriteSceneEvent(event);
    G_GlesTraceSession->ActivateScene(G_GlesTraceSession->RegisterScene(event.scene_name, event.scene_source));
}

void OnSceneEnd(GlesDevice9 *device)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceSceneEvent event;
    event.header = MakeHeader("scene_end");
    event.scene_event_type = GlesTraceSceneEventType::DESTROYED;
    event.header.scene_id = G_GlesTraceSession->ActiveSceneId();
    event.header.scene_generation = G_GlesTraceSession->CurrentSceneGeneration();

    G_GlesTraceSession->WriteSceneEvent(event);
}

void OnFrameBegin(GlesDevice9 *device)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceFrameEvent event;
    event.header = MakeHeader("frame_begin");
    event.frame_type = GlesTraceFrameEvent::Type::BEGIN;

    G_GlesTraceSession->WriteFrameEvent(event);
}

void OnFrameEnd(GlesDevice9 *device, double cpuMs, double swapMs)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceFrameEvent event;
    event.header = MakeHeader("frame_end");
    event.frame_type = GlesTraceFrameEvent::Type::END;
    event.cpu_ms = cpuMs;
    event.swap_ms = swapMs;

    // Get counters from device
    if (device) {
        event.draws_submitted = DeviceAccess::MilestoneCounters(*device).substr(0, 10).empty() ? 0 : DeviceAccess::Draws(*device);
        // Would need access to device's frame stats
    }

    G_GlesTraceSession->WriteFrameEvent(event);
    G_GlesTraceSession->NextFrame();
    G_GlesTraceSession->WriteBufferedEvents(); // Periodic flush
}

void OnPassBegin(GlesDevice9 *device, const char *passName, const GlesProgram &program, GLuint fboId)
{
    if (!GlesTrace_IsActive()) return;

    GlesTracePassEvent event;
    event.header = MakeHeader("pass_begin");
    event.pass_type = GlesTracePassEvent::Type::BEGIN;
    event.pass_name = passName ? passName : "unknown";
    event.program_key = program.Key;
    event.program_id = program.Program;
    event.fbo_id = fboId;

    // Get FBO dimensions from device
    if (device) {
        event.fbo_width = DeviceAccess::FrameWidth(*device);
        event.fbo_height = DeviceAccess::FrameHeight(*device);
    }

    G_GlesTraceSession->WritePassEvent(event);
}

void OnPassEnd(GlesDevice9 *device, const char *passName, uint64_t draws, uint64_t vertices, double cpuMs, double gpuMs)
{
    if (!GlesTrace_IsActive()) return;

    GlesTracePassEvent event;
    event.header = MakeHeader("pass_end");
    event.pass_type = GlesTracePassEvent::Type::END;
    event.pass_name = passName ? passName : "unknown";
    event.draws = draws;
    event.vertices = vertices;
    event.cpu_ms = cpuMs;
    event.gpu_ms = gpuMs;

    G_GlesTraceSession->WritePassEvent(event);
}

void OnDrawBegin(GlesDevice9 *device, const PosixDevice9::DrawCall &call, const GlesProgram &program,
                 uint32_t fvf, const GlesShaders::Layout &layout, GLuint vertexBuffer, GLuint indexBuffer,
                 uint32_t baseOffset, int baseVertex, uint32_t passIndex)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceDrawEvent event;
    event.header = MakeHeader("draw_begin");
    event.pass_index = passIndex;
    event.program_id = program.Program;
    event.program_key = program.Key;
    event.fvf = fvf;
    event.vertex_layout_key = "fvf_0x" + std::to_string(fvf); // Simplified
    event.primitive_type = call.Type == D3DPT_TRIANGLELIST ? GL_TRIANGLES : 0; // Simplified
    event.vertex_count = call.PrimitiveCount * 3; // Simplified
    event.index_count = call.Indexed ? call.PrimitiveCount * 3 : 0;
    event.primitive_count = call.PrimitiveCount;
    event.vertex_buffer = vertexBuffer;
    event.index_buffer = indexBuffer;
    event.vertex_offset = baseOffset;
    event.index_offset = call.StartIndex;
    event.base_vertex = baseVertex;
    event.fbo_id = device ? DeviceAccess::FrameBackTarget(*device) : 0;

    // Viewport from device
    if (device) {
        const D3DVIEWPORT9 &viewport = DeviceAccess::Viewport(*device);
        event.viewport[0] = viewport.X;
        event.viewport[1] = viewport.Y;
        event.viewport[2] = viewport.Width;
        event.viewport[3] = viewport.Height;
    }

    // State snapshot
    event.depth_test = device && (DeviceAccess::RenderState(*device, D3DRS_ZENABLE) != 0);
    event.depth_write = device && (DeviceAccess::RenderState(*device, D3DRS_ZWRITEENABLE) != 0);
    event.stencil_test = device && (DeviceAccess::RenderState(*device, D3DRS_STENCILENABLE) != 0);
    event.blend_enabled = device && (DeviceAccess::RenderState(*device, D3DRS_ALPHABLENDENABLE) != 0);
    event.cull_enabled = device && (DeviceAccess::RenderState(*device, D3DRS_CULLMODE) != D3DCULL_NONE);

    G_GlesTraceSession->WriteDrawEvent(event);
}

void OnDrawEnd(GlesDevice9 *device, const PosixDevice9::DrawCall &call, const GlesProgram &program,
               GlesTraceDrawEvent::Result result, const std::string &refusal, GLenum glError)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceDrawEvent event;
    event.header = MakeHeader("draw_end");
    event.result = result;
    event.refusal_reason = refusal;
    event.gl_error = glError;

    G_GlesTraceSession->WriteDrawEvent(event);
}

void OnTextureCreate(GlesResources *resources, PosixImage &image, const Gles_Owner &owner, GLuint glTexture, const std::string &refusal)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceTextureEvent event;
    event.header = MakeHeader("texture_create");
    event.type = refusal.empty() ? GlesTraceTextureEvent::Type::CREATE : GlesTraceTextureEvent::Type::UPLOAD_FAILED;
    event.gl_texture_id = glTexture;
    event.engine_identity = std::to_string(reinterpret_cast<uintptr_t>(owner.Identity)) + "_" + std::to_string(owner.Lifetime);
    event.width = image.width();
    event.height = image.height();
    event.upload_success = refusal.empty();
    event.upload_failure_reason = refusal;

    G_GlesTraceSession->WriteTextureEvent(event);
}

void OnTextureUpload(GlesResources *resources, PosixImage &image, GLuint glTexture, uint64_t bytes, bool success, const std::string &refusal)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceTextureEvent event;
    event.header = MakeHeader("texture_upload");
    event.type = success ? GlesTraceTextureEvent::Type::UPLOAD : GlesTraceTextureEvent::Type::UPLOAD_FAILED;
    event.gl_texture_id = glTexture;
    event.upload_bytes = bytes;
    event.upload_success = success;
    event.upload_failure_reason = refusal;

    G_GlesTraceSession->WriteTextureEvent(event);
}

void OnTextureDelete(GlesResources *resources, const PosixImage *image, GLuint glTexture)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceTextureEvent event;
    event.header = MakeHeader("texture_delete");
    event.type = GlesTraceTextureEvent::Type::DELETE;
    event.gl_texture_id = glTexture;

    G_GlesTraceSession->WriteTextureEvent(event);
}

void OnTextureBind(GlesResources *resources, GLuint glTexture, uint32_t unit, const Gles_Owner &owner)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceTextureEvent event;
    event.header = MakeHeader("texture_bind");
    event.type = GlesTraceTextureEvent::Type::BIND;
    event.gl_texture_id = glTexture;
    event.texture_unit = unit;

    G_GlesTraceSession->WriteTextureEvent(event);
}

void OnSamplerBind(GlesState *state, GLuint sampler, uint32_t unit,
                   GLint minFilter, GLint magFilter, GLint wrapS, GLint wrapT,
                   GLint maxAnisotropy, GLfloat lodBias, GLfloat minLod, bool border, const GLfloat borderColour[4])
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceTextureEvent event;
    event.header = MakeHeader("sampler_bind");
    event.type = GlesTraceTextureEvent::Type::SAMPLER_BIND;
    event.gl_texture_id = sampler;
    event.texture_unit = unit;
    event.sampler_min_filter = minFilter;
    event.sampler_mag_filter = magFilter;
    event.sampler_wrap_s = wrapS;
    event.sampler_wrap_t = wrapT;
    event.sampler_max_anisotropy = maxAnisotropy;
    event.sampler_lod_bias = lodBias;
    event.sampler_min_lod = minLod;
    event.sampler_border = border;
    for (int i = 0; i < 4; ++i) {
        event.sampler_border_color[i] = borderColour[i];
    }

    G_GlesTraceSession->WriteTextureEvent(event);
}

void OnTextureCacheHit(GlesResources *resources, GLuint glTexture)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceTextureEvent event;
    event.header = MakeHeader("texture_cache_hit");
    event.type = GlesTraceTextureEvent::Type::CACHE_HIT;
    event.gl_texture_id = glTexture;

    G_GlesTraceSession->WriteTextureEvent(event);
}

void OnTextureCacheMiss(GlesResources *resources, const PosixImage *image)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceTextureEvent event;
    event.header = MakeHeader("texture_cache_miss");
    event.type = GlesTraceTextureEvent::Type::CACHE_MISS;

    G_GlesTraceSession->WriteTextureEvent(event);
}

void OnBufferCreate(GlesResources *resources, PosixBufferStorage &storage, GLenum target, GLuint glBuffer, GLenum usage)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceBufferEvent event;
    event.header = MakeHeader("buffer_create");
    event.type = GlesTraceBufferEvent::Type::CREATE;
    event.gl_buffer_id = glBuffer;
    event.target = target;
    event.size_bytes = storage.length();
    event.usage = usage;

    G_GlesTraceSession->WriteBufferEvent(event);
}

void OnBufferUpload(GlesResources *resources, PosixBufferStorage &storage, GLenum target, GLuint glBuffer, uint64_t bytes, bool success, const std::string &refusal)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceBufferEvent event;
    event.header = MakeHeader("buffer_upload");
    event.type = success ? GlesTraceBufferEvent::Type::UPLOAD : GlesTraceBufferEvent::Type::VALIDATION_FAILED;
    event.gl_buffer_id = glBuffer;
    event.size_bytes = bytes;

    G_GlesTraceSession->WriteBufferEvent(event);
}

void OnBufferSubUpload(GlesResources *resources, PosixBufferStorage &storage, GLenum target, GLuint glBuffer, uint64_t bytes)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceBufferEvent event;
    event.header = MakeHeader("buffer_sub_upload");
    event.type = GlesTraceBufferEvent::Type::SUB_UPLOAD;
    event.gl_buffer_id = glBuffer;
    event.size_bytes = bytes;

    G_GlesTraceSession->WriteBufferEvent(event);
}

void OnBufferDelete(GlesResources *resources, const PosixBufferStorage *storage, GLuint glBuffer)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceBufferEvent event;
    event.header = MakeHeader("buffer_delete");
    event.type = GlesTraceBufferEvent::Type::DELETE;
    event.gl_buffer_id = glBuffer;

    G_GlesTraceSession->WriteBufferEvent(event);
}

void OnBufferBind(GlesResources *resources, GLenum target, GLuint glBuffer)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceBufferEvent event;
    event.header = MakeHeader("buffer_bind");
    event.type = GlesTraceBufferEvent::Type::BIND;
    event.gl_buffer_id = glBuffer;
    event.target = target;

    G_GlesTraceSession->WriteBufferEvent(event);
}

void OnBufferBindState(GlesState *state, GLenum target, GLuint buffer)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceBufferEvent event;
    event.header = MakeHeader("buffer_bind_state");
    event.type = GlesTraceBufferEvent::Type::BIND;
    event.gl_buffer_id = buffer;
    event.target = target;

    G_GlesTraceSession->WriteBufferEvent(event);
}

void OnBufferValidationFailed(GlesResources *resources, const PosixBufferStorage *storage, const std::string &reason)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceBufferEvent event;
    event.header = MakeHeader("buffer_validation_failed");
    event.type = GlesTraceBufferEvent::Type::VALIDATION_FAILED;
    event.validation_failure = reason;

    G_GlesTraceSession->WriteBufferEvent(event);
}

void OnShaderCompileStart(GlesShaders *shaders, GLenum stage, const std::string &source, const std::string &variantKey)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("shader_compile_start");
    event.type = GlesTraceShaderEvent::Type::COMPILE_START;
    event.shader_type = stage;
    event.variant_key = variantKey;
    event.source_fingerprint = "sha256:" + variantKey; // Placeholder

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnShaderCompileResult(GlesShaders *shaders, GLenum stage, GLuint shaderId, const std::string &variantKey, bool success, const std::string &log)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("shader_compile_result");
    event.type = GlesTraceShaderEvent::Type::COMPILE_RESULT;
    event.shader_id = shaderId;
    event.shader_type = stage;
    event.variant_key = variantKey;
    event.compile_success = success;
    event.compiler_log = log;

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnProgramLinkStart(GlesShaders *shaders, const std::string &programKey, const std::string &vertexSource, const std::string &pixelSource)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("program_link_start");
    event.type = GlesTraceShaderEvent::Type::LINK_START;
    event.program_key = programKey;

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnProgramLinkResult(GlesShaders *shaders, GLuint programId, const std::string &programKey, bool success, const std::string &log)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("program_link_result");
    event.type = GlesTraceShaderEvent::Type::LINK_RESULT;
    event.program_id = programId;
    event.program_key = programKey;
    event.link_success = success;
    event.linker_log = log;

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnProgramBind(GlesShaders *shaders, const GlesProgram &program)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("program_bind");
    event.type = GlesTraceShaderEvent::Type::PROGRAM_BIND;
    event.program_id = program.Program;
    event.program_key = program.Key;
    event.engine_vertex_name = program.EngineVertexName;
    event.engine_pixel_name = program.EnginePixelName;

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnProgramUnbind(GlesShaders *shaders, GLuint programId)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("program_unbind");
    event.type = GlesTraceShaderEvent::Type::PROGRAM_UNBIND;
    event.program_id = programId;

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnUniformUpdate(GlesShaders *shaders, GLuint programId, const std::string &name, int32_t location, bool skipped, const std::string &reason)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("uniform_update");
    event.type = skipped ? GlesTraceShaderEvent::Type::UNIFORM_SKIPPED : GlesTraceShaderEvent::Type::UNIFORM_UPDATE;
    event.program_id = programId;
    event.uniform_name = name;
    event.uniform_location = location;
    event.update_skipped = skipped;
    event.skip_reason = reason;

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnSamplerAssign(GlesShaders *shaders, GLuint programId, const std::string &name, int32_t location, uint32_t unit)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("sampler_assign");
    event.type = GlesTraceShaderEvent::Type::SAMPLER_ASSIGN;
    event.program_id = programId;
    event.samplers.push_back({name, location, unit});

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnFallbackSelected(GlesShaders *shaders, const std::string &reason, const std::string &fallbackKey)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("fallback_selected");
    event.type = GlesTraceShaderEvent::Type::FALLBACK_SELECTED;
    event.fallback_reason = reason;
    event.fallback_program_key = fallbackKey;

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnUnsupportedFeature(GlesShaders *shaders, const std::string &feature)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceShaderEvent event;
    event.header = MakeHeader("unsupported_feature");
    event.type = GlesTraceShaderEvent::Type::UNSUPPORTED_FEATURE;
    event.details = feature;

    G_GlesTraceSession->WriteShaderEvent(event);
}

void OnFramebufferCreate(GlesResources *resources, IDirect3DSurface9 *colour, IDirect3DSurface9 *depth, unsigned width, unsigned height, GLuint fbo, const std::string &refusal)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceFramebufferEvent event;
    event.header = MakeHeader("framebuffer_create");
    event.type = refusal.empty() ? GlesTraceFramebufferEvent::Type::CREATE : GlesTraceFramebufferEvent::Type::COMPLETENESS_CHECK;
    event.fbo_id = fbo;
    event.width = width;
    event.height = height;
    event.is_complete = refusal.empty();

    G_GlesTraceSession->WriteFramebufferEvent(event);
}

void OnFramebufferBind(GlesResources *resources, GLuint fbo, unsigned width, unsigned height)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceFramebufferEvent event;
    event.header = MakeHeader("framebuffer_bind");
    event.type = GlesTraceFramebufferEvent::Type::BIND;
    event.fbo_id = fbo;
    event.width = width;
    event.height = height;

    G_GlesTraceSession->WriteFramebufferEvent(event);
}

void OnFramebufferBindState(GlesState *state, GLuint fbo)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceFramebufferEvent event;
    event.header = MakeHeader("framebuffer_bind_state");
    event.type = GlesTraceFramebufferEvent::Type::BIND;
    event.fbo_id = fbo;
    event.is_default_framebuffer = (fbo == 0);

    G_GlesTraceSession->WriteFramebufferEvent(event);
}

void OnFramebufferDelete(GlesResources *resources, GLuint fbo)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceFramebufferEvent event;
    event.header = MakeHeader("framebuffer_delete");
    event.type = GlesTraceFramebufferEvent::Type::DELETE;
    event.fbo_id = fbo;

    G_GlesTraceSession->WriteFramebufferEvent(event);
}

void OnFramebufferCompletenessCheck(GlesResources *resources, GLuint fbo, GLenum status, unsigned width, unsigned height)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceFramebufferEvent event;
    event.header = MakeHeader("framebuffer_completeness");
    event.type = GlesTraceFramebufferEvent::Type::COMPLETENESS_CHECK;
    event.fbo_id = fbo;
    event.completeness_status = status;
    event.is_complete = (status == GL_FRAMEBUFFER_COMPLETE);
    event.width = width;
    event.height = height;

    G_GlesTraceSession->WriteFramebufferEvent(event);
}

void OnFramebufferClear(GlesDevice9 *device, GLuint fbo, const float color[4], float depth, uint32_t stencil)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceFramebufferEvent event;
    event.header = MakeHeader("framebuffer_clear");
    event.type = GlesTraceFramebufferEvent::Type::CLEAR;
    event.fbo_id = fbo;
    if (color) {
        event.clear_color[0] = color[0];
        event.clear_color[1] = color[1];
        event.clear_color[2] = color[2];
        event.clear_color[3] = color[3];
    }
    event.clear_depth = depth;
    event.clear_stencil = stencil;

    G_GlesTraceSession->WriteFramebufferEvent(event);
}

void OnFramebufferBlit(GlesDevice9 *device, GLuint srcFbo, GLuint dstFbo, unsigned srcW, unsigned srcH, unsigned dstW, unsigned dstH)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceFramebufferEvent event;
    event.header = MakeHeader("framebuffer_blit");
    event.type = GlesTraceFramebufferEvent::Type::BLIT;
    event.fbo_id = dstFbo;
    event.width = dstW;
    event.height = dstH;

    G_GlesTraceSession->WriteFramebufferEvent(event);
}

void OnStateSnapshot(GlesState *state, const char *trigger)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceStateEvent event;
    event.header = MakeHeader("state_snapshot");
    event.type = GlesTraceStateEvent::Type::SNAPSHOT;

    StateAccess::FillSnapshot(*state, event);

    G_GlesTraceSession->WriteStateEvent(event);
}

void StateAccess::FillSnapshot(const GlesState &state, GlesTraceStateEvent &event)
{
    event.depth_test = (state.Capabilities & (3u << (2 * GlesState::CAPABILITY_DEPTH_TEST))) == (GlesState::CAPABILITY_ENABLED << (2 * GlesState::CAPABILITY_DEPTH_TEST));
    event.depth_func = state.DepthFunction;
    event.depth_write = state.DepthWrite;
    event.stencil_test = (state.Capabilities & (3u << (2 * GlesState::CAPABILITY_STENCIL_TEST))) == (GlesState::CAPABILITY_ENABLED << (2 * GlesState::CAPABILITY_STENCIL_TEST));
    event.stencil_func = state.StencilFunction;
    event.stencil_ref = state.StencilReference;
    event.stencil_val_mask = state.StencilValueMask;
    event.stencil_wr_mask = state.StencilWrite;
    event.stencil_fail = state.StencilFail;
    event.stencil_zfail = state.StencilDepthFail;
    event.stencil_pass = state.StencilPass;

    event.stencil_two_sided = state.Known_Bit(GlesState::KNOWN_BACK_STENCIL_FUNCTION);
    event.back_stencil_func = state.BackStencilFunction;
    event.back_stencil_ref = state.BackStencilReference;
    event.back_stencil_val_mask = state.BackStencilValueMask;
    event.back_stencil_wr_mask = state.BackStencilWrite;
    event.back_stencil_fail = state.BackStencilFail;
    event.back_stencil_zfail = state.BackStencilDepthFail;
    event.back_stencil_pass = state.BackStencilPass;

    event.blend_enabled = (state.Capabilities & (3u << (2 * GlesState::CAPABILITY_BLEND))) == (GlesState::CAPABILITY_ENABLED << (2 * GlesState::CAPABILITY_BLEND));
    event.blend_src = state.BlendSource;
    event.blend_dst = state.BlendDestination;
    event.blend_src_alpha = state.BlendSourceAlpha;
    event.blend_dst_alpha = state.BlendDestinationAlpha;
    event.blend_eq = state.BlendEquation;
    event.blend_alpha_eq = state.BlendAlphaEquation;
    event.blend_color[0] = state.BlendColourRed;
    event.blend_color[1] = state.BlendColourGreen;
    event.blend_color[2] = state.BlendColourBlue;
    event.blend_color[3] = state.BlendColourAlpha;

    event.cull_enabled = (state.Capabilities & (3u << (2 * GlesState::CAPABILITY_CULL_FACE))) == (GlesState::CAPABILITY_ENABLED << (2 * GlesState::CAPABILITY_CULL_FACE));
    event.cull_face = state.CullFaceMode;
    event.front_face_winding = state.FrontFaceWinding;

    event.scissor_enabled = (state.Capabilities & (3u << (2 * GlesState::CAPABILITY_SCISSOR_TEST))) == (GlesState::CAPABILITY_ENABLED << (2 * GlesState::CAPABILITY_SCISSOR_TEST));
    event.scissor[0] = state.ScissorX;
    event.scissor[1] = state.ScissorY;
    event.scissor[2] = state.ScissorWidth;
    event.scissor[3] = state.ScissorHeight;

    event.viewport[0] = state.ViewportX;
    event.viewport[1] = state.ViewportY;
    event.viewport[2] = state.ViewportWidth;
    event.viewport[3] = state.ViewportHeight;

    event.color_mask[0] = (state.ColourMaskBits & 1) != 0;
    event.color_mask[1] = (state.ColourMaskBits & 2) != 0;
    event.color_mask[2] = (state.ColourMaskBits & 4) != 0;
    event.color_mask[3] = (state.ColourMaskBits & 8) != 0;

    event.polygon_offset = (state.Capabilities & (3u << (2 * GlesState::CAPABILITY_POLYGON_OFFSET))) == (GlesState::CAPABILITY_ENABLED << (2 * GlesState::CAPABILITY_POLYGON_OFFSET));
    event.offset_factor = state.OffsetFactor;
    event.offset_units = state.OffsetUnits;

    event.active_texture_count = 0;
    for (unsigned unit = 0; unit < GlesState::TEXTURE_UNITS; ++unit) {
        if (state.TextureUnitKnown[unit] && state.BoundTexture[unit] != 0) {
            event.active_texture_count++;
        }
    }

    event.program = state.Program;

    event.enabled_attributes = 0;
    for (unsigned slot = 0; slot < GlesState::ATTRIBUTE_SLOTS; ++slot) {
        if (state.Attributes[slot].EnabledKnown && state.Attributes[slot].Enabled) {
            event.enabled_attributes++;
        }
    }
}

void OnGpuError(GlesDevice9 *device, const char *site, GLenum error, const std::string &details)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceErrorEvent event;
    event.header = MakeHeader("gpu_error");
    event.severity = GlesTraceErrorEvent::Severity::ERROR;
    event.rule_id = "GL_ERROR_" + std::string(site);
    event.anomaly_category = "gpu_error";
    event.observed_values = "{\"site\":\"" + std::string(site) + "\",\"error\":\"" + std::to_string(error) + "\"}";
    event.expected_condition = "No GL error";
    event.confidence = "high";
    event.details = details;

    G_GlesTraceSession->WriteErrorEvent(event);
}

void ReportAnomaly(GlesDevice9 *device, GlesTraceErrorEvent::Severity severity, const std::string &ruleId,
                   const std::string &category, uint32_t passIndex,
                   const std::vector<uint64_t> &eventIds,
                   const std::string &observed, const std::string &expected, const std::string &confidence,
                   const std::string &details)
{
    if (!GlesTrace_IsActive()) return;

    GlesTraceErrorEvent event;
    event.header = MakeHeader("anomaly");
    event.severity = severity;
    event.rule_id = ruleId;
    event.anomaly_category = category;
    event.pass_index = passIndex;
    event.event_ids = eventIds;
    event.observed_values = observed;
    event.expected_condition = expected;
    event.confidence = confidence;
    event.details = details;

    G_GlesTraceSession->WriteErrorEvent(event);
}

void OnTerrainMapInfo(GlesDevice9 *device, uint32_t width, uint32_t height, uint32_t tileSize)
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_map_info");
    event.type = GlesTraceTerrainEvent::Type::MAP_INFO;
    event.map_width = width;
    event.map_height = height;
    event.tile_size = tileSize;

    G_GlesTraceSession->WriteTerrainEvent(event);
}

void OnTerrainTileWindow(GlesDevice9 *device, int32_t minX, int32_t minY, int32_t maxX, int32_t maxY, uint32_t visible, uint32_t culled)
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_tile_window");
    event.type = GlesTraceTerrainEvent::Type::TILE_WINDOW;
    event.min_tile_x = minX;
    event.min_tile_y = minY;
    event.max_tile_x = maxX;
    event.max_tile_y = maxY;
    event.visible_tiles = visible;
    event.culled_tiles = culled;

    G_GlesTraceSession->WriteTerrainEvent(event);
}

void OnTerrainTileVisibility(GlesDevice9 *device, int32_t tileX, int32_t tileY, bool visible, const char *reason)
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_tile_visibility");
    event.type = GlesTraceTerrainEvent::Type::TILE_VISIBILITY;
    event.tile_x = tileX;
    event.tile_y = tileY;
    event.draw_result = visible ? GlesTraceTerrainEvent::DrawResult::SUBMITTED : GlesTraceTerrainEvent::DrawResult::CULLED;
    event.rejection_reason = reason ? reason : "";

    G_GlesTraceSession->WriteTerrainEvent(event);
}

void OnTerrainTileGeometry(GlesDevice9 *device, int32_t tileX, int32_t tileY, uint32_t vertices, uint32_t indices, const float uvMin[2], const float uvMax[2])
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_tile_geometry");
    event.type = GlesTraceTerrainEvent::Type::TILE_GEOMETRY;
    event.tile_x = tileX;
    event.tile_y = tileY;
    event.tile_vertex_count = vertices;
    event.tile_index_count = indices;
    if (uvMin) { event.tile_uv_min[0] = uvMin[0]; event.tile_uv_min[1] = uvMin[1]; }
    if (uvMax) { event.tile_uv_max[0] = uvMax[0]; event.tile_uv_max[1] = uvMax[1]; }

    G_GlesTraceSession->WriteTerrainEvent(event);
}

void OnTerrainAtlasInfo(GlesDevice9 *device, uint32_t width, uint32_t height, GLenum format, uint32_t tiles, const std::string &fingerprint)
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_atlas_info");
    event.type = GlesTraceTerrainEvent::Type::ATLAS_INFO;
    event.atlas_width = width;
    event.atlas_height = height;
    event.atlas_format = format;
    event.atlas_tiles = tiles;
    event.atlas_fingerprint = fingerprint;

    G_GlesTraceSession->WriteTerrainEvent(event);
}

void OnTerrainAtlasUpload(GlesDevice9 *device, GLuint glTexture, uint64_t bytes, bool success)
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_atlas_upload");
    event.type = GlesTraceTerrainEvent::Type::ATLAS_UPLOAD;
    event.base_texture = glTexture;
    event.rejection_reason = success ? "" : "upload_failed";

    G_GlesTraceSession->WriteTerrainEvent(event);
}

void OnTerrainShaderSelect(GlesDevice9 *device, GLuint program, const std::string &key)
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_shader_select");
    event.type = GlesTraceTerrainEvent::Type::SHADER_SELECT;
    event.terrain_program = program;
    event.terrain_program_key = key;

    G_GlesTraceSession->WriteTerrainEvent(event);
}

void OnTerrainTextureBindings(GlesDevice9 *device, GLuint base, GLuint detail, GLuint lightmap, GLuint shroud)
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_texture_bindings");
    event.type = GlesTraceTerrainEvent::Type::TEXTURE_BINDINGS;
    event.base_texture = base;
    event.detail_texture = detail;
    event.lightmap_texture = lightmap;
    event.shroud_texture = shroud;

    G_GlesTraceSession->WriteTerrainEvent(event);
}

void OnTerrainDrawResult(GlesDevice9 *device, int32_t tileX, int32_t tileY, GlesTraceTerrainEvent::DrawResult result, const std::string &reason, GLuint fbo, bool hasDepth, bool hasStencil)
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_draw_result");
    event.type = (result == GlesTraceTerrainEvent::DrawResult::SUBMITTED) ? GlesTraceTerrainEvent::Type::DRAW_SUBMITTED : GlesTraceTerrainEvent::Type::DRAW_REJECTED;
    event.tile_x = tileX;
    event.tile_y = tileY;
    event.draw_result = result;
    event.rejection_reason = reason;
    event.fbo_id = fbo;
    event.fbo_has_depth = hasDepth;
    event.fbo_has_stencil = hasStencil;

    G_GlesTraceSession->WriteTerrainEvent(event);
}

void OnTerrainReadback(GlesDevice9 *device, const std::vector<uint8_t> &data, uint32_t w, uint32_t h, GLenum format, const std::string &stage)
{
    if (!GlesTrace_IsActive() || !G_GlesTraceSession->GetConfig().TraceTerrain || !G_GlesTraceSession->GetConfig().TraceReadback) return;

    GlesTraceTerrainEvent event;
    event.header = MakeHeader("terrain_readback");
    event.type = GlesTraceTerrainEvent::Type::READBACK_SAMPLE;
    event.readback_width = w;
    event.readback_height = h;
    event.readback_format = format;
    event.readback_stage = stage;

    G_GlesTraceSession->WriteTerrainEvent(event);
}

} // namespace GlesTrace