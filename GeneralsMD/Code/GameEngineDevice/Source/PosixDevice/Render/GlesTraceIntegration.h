// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** GLES Trace Integration Points
**
** Functions called from GlesDevice9, GlesResources, GlesShaders, GlesState to emit
** trace events.  These are thin wrappers that check if tracing is active and
** construct events with the common header.
*/

#pragma once

#ifndef GLESTRACEINTEGRATION_H
#define GLESTRACEINTEGRATION_H

#include "GlesTraceTypes.h"
#include "GlesTraceSession.h"
#include "GlesShaders.h"
#include "GlesState.h"
#include "GlesResources.h"
#include "PosixDevice9.h"

#include <string>

// Forward declarations
struct GlesContext;
class GlesDevice9;
class GlesResources;
class GlesState;
struct GlesProgram;
struct VertexPipelineDescription;
struct CombinerDescription;
class PosixImage;
class PosixTexture9;
class PosixBufferStorage;
class PosixSurface9;
struct IDirect3DSurface9;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;

namespace GlesTrace
{

// --- Session Lifecycle ---

/// Initialize tracing at device creation
bool Init(const GlesContext &context);

/// Shutdown tracing at device destruction
void Shutdown(const GlesTraceSessionSummary &summary);

// --- Scene/Frame/Pass ---

/// Called at BeginScene
void OnSceneBegin(GlesDevice9 *device, const char *sceneName = nullptr, const char *sceneSource = nullptr);

/// Called at EndScene
void OnSceneEnd(GlesDevice9 *device);

/// Called at first draw/clear of frame
void OnFrameBegin(GlesDevice9 *device);

/// Called at Present (after swap)
void OnFrameEnd(GlesDevice9 *device, double cpuMs, double swapMs);

/// Called at pass boundaries (terrain, water, shadow, UI, etc.)
void OnPassBegin(GlesDevice9 *device, const char *passName, const GlesProgram &program, GLuint fboId);
void OnPassEnd(GlesDevice9 *device, const char *passName, uint64_t draws, uint64_t vertices, double cpuMs, double gpuMs = 0.0);

// --- Draw Calls ---

/// Called for every draw in Gpu_Draw (before submission)
void OnDrawBegin(GlesDevice9 *device, const PosixDevice9::DrawCall &call, const GlesProgram &program,
                 uint32_t fvf, const GlesShaders::Layout &layout, GLuint vertexBuffer, GLuint indexBuffer,
                 uint32_t baseOffset, int baseVertex, uint32_t passIndex);

/// Called after draw submission (with result)
void OnDrawEnd(GlesDevice9 *device, const PosixDevice9::DrawCall &call, const GlesProgram &program,
               GlesTraceDrawEvent::Result result, const std::string &refusal = "", GLenum glError = 0);

// --- Textures ---

/// Texture creation/upload
void OnTextureCreate(GlesResources *resources, PosixImage &image, const Gles_Owner &owner, GLuint glTexture, const std::string &refusal);
void OnTextureUpload(GlesResources *resources, PosixImage &image, GLuint glTexture, uint64_t bytes, bool success, const std::string &refusal);
void OnTextureDelete(GlesResources *resources, const PosixImage *image, GLuint glTexture);
void OnTextureBind(GlesResources *resources, GLuint glTexture, uint32_t unit, const Gles_Owner &owner);
void OnTextureCacheHit(GlesResources *resources, GLuint glTexture);
void OnTextureCacheMiss(GlesResources *resources, const PosixImage *image);

// --- Buffers ---

void OnBufferCreate(GlesResources *resources, PosixBufferStorage &storage, GLenum target, GLuint glBuffer, GLenum usage);
void OnBufferUpload(GlesResources *resources, PosixBufferStorage &storage, GLenum target, GLuint glBuffer, uint64_t bytes, bool success, const std::string &refusal);
void OnBufferSubUpload(GlesResources *resources, PosixBufferStorage &storage, GLenum target, GLuint glBuffer, uint64_t bytes);
void OnBufferDelete(GlesResources *resources, const PosixBufferStorage *storage, GLuint glBuffer);
void OnBufferBind(GlesResources *resources, GLenum target, GLuint glBuffer);
void OnBufferValidationFailed(GlesResources *resources, const PosixBufferStorage *storage, const std::string &reason);

// --- Shaders/Programs ---

void OnShaderCompileStart(GlesShaders *shaders, GLenum stage, const std::string &source, const std::string &variantKey);
void OnShaderCompileResult(GlesShaders *shaders, GLenum stage, GLuint shaderId, const std::string &variantKey, bool success, const std::string &log);
void OnProgramLinkStart(GlesShaders *shaders, const std::string &programKey, const std::string &vertexSource, const std::string &pixelSource);
void OnProgramLinkResult(GlesShaders *shaders, GLuint programId, const std::string &programKey, bool success, const std::string &log);
void OnProgramBind(GlesShaders *shaders, const GlesProgram &program);
void OnProgramUnbind(GlesShaders *shaders, GLuint programId);
void OnUniformUpdate(GlesShaders *shaders, GLuint programId, const std::string &name, int32_t location, bool skipped, const std::string &reason);
void OnSamplerAssign(GlesShaders *shaders, GLuint programId, const std::string &name, int32_t location, uint32_t unit);
void OnFallbackSelected(GlesShaders *shaders, const std::string &reason, const std::string &fallbackKey);
void OnUnsupportedFeature(GlesShaders *shaders, const std::string &feature);

// --- State Cache Sampler/Texture/Framebuffer/Buffer binds ---
void OnSamplerBind(GlesState *state, GLuint sampler, uint32_t unit,
                   GLint minFilter, GLint magFilter, GLint wrapS, GLint wrapT,
                   GLint maxAnisotropy, GLfloat lodBias, GLfloat minLod, bool border, const GLfloat borderColour[4]);
void OnFramebufferBindState(GlesState *state, GLuint fbo);
void OnBufferBindState(GlesState *state, GLenum target, GLuint buffer);
void OnStateSnapshot(GlesState *state, const char *trigger);

// --- Framebuffers ---

void OnFramebufferCreate(GlesResources *resources, IDirect3DSurface9 *colour, IDirect3DSurface9 *depth, unsigned width, unsigned height, GLuint fbo, const std::string &refusal);
void OnFramebufferBind(GlesResources *resources, GLuint fbo, unsigned width, unsigned height);
void OnFramebufferDelete(GlesResources *resources, GLuint fbo);
void OnFramebufferCompletenessCheck(GlesResources *resources, GLuint fbo, GLenum status, unsigned width, unsigned height);
void OnFramebufferClear(GlesDevice9 *device, GLuint fbo, const float color[4], float depth, uint32_t stencil);
void OnFramebufferBlit(GlesDevice9 *device, GLuint srcFbo, GLuint dstFbo, unsigned srcW, unsigned srcH, unsigned dstW, unsigned dstH);

// --- State Changes (Snapshot) ---

void OnStateSnapshot(GlesState *state, const char *trigger);

// --- GL Errors ---

void OnGpuError(GlesDevice9 *device, const char *site, GLenum error, const std::string &details);

// --- Anomalies ---

void ReportAnomaly(GlesDevice9 *device, GlesTraceErrorEvent::Severity severity, const std::string &ruleId,
                   const std::string &category, uint32_t passIndex,
                   const std::vector<uint64_t> &eventIds,
                   const std::string &observed, const std::string &expected, const std::string &confidence,
                   const std::string &details = "");

// --- Terrain Forensics ---

void OnTerrainMapInfo(GlesDevice9 *device, uint32_t width, uint32_t height, uint32_t tileSize);
void OnTerrainTileWindow(GlesDevice9 *device, int32_t minX, int32_t minY, int32_t maxX, int32_t maxY, uint32_t visible, uint32_t culled);
void OnTerrainTileVisibility(GlesDevice9 *device, int32_t tileX, int32_t tileY, bool visible, const char *reason);
void OnTerrainTileGeometry(GlesDevice9 *device, int32_t tileX, int32_t tileY, uint32_t vertices, uint32_t indices, const float uvMin[2], const float uvMax[2]);
void OnTerrainAtlasInfo(GlesDevice9 *device, uint32_t width, uint32_t height, GLenum format, uint32_t tiles, const std::string &fingerprint);
void OnTerrainAtlasUpload(GlesDevice9 *device, GLuint glTexture, uint64_t bytes, bool success);
void OnTerrainShaderSelect(GlesDevice9 *device, GLuint program, const std::string &key);
void OnTerrainTextureBindings(GlesDevice9 *device, GLuint base, GLuint detail, GLuint lightmap, GLuint shroud);
void OnTerrainDrawResult(GlesDevice9 *device, int32_t tileX, int32_t tileY, GlesTraceTerrainEvent::DrawResult result, const std::string &reason, GLuint fbo, bool hasDepth, bool hasStencil);
void OnTerrainReadback(GlesDevice9 *device, const std::vector<uint8_t> &data, uint32_t w, uint32_t h, GLenum format, const std::string &stage);

// --- Helper: Build common header ---
GlesTraceEventHeader MakeHeader(const char *eventType);

} // namespace GlesTrace

#endif // GLESTRACEINTEGRATION_H