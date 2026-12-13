// Link stubs for the GLES trace hooks.
//
// The host tests compile the renderer's state and resource code, which calls the trace hooks
// unconditionally.  The real implementation (GlesTraceIntegration.cpp) needs a GL context and
// the session files, so the tests link these no-ops instead.  Tracing is off in host builds, so
// every hook is a no-op and Init reports that no session was created.

#include "GlesTraceIntegration.h"

namespace GlesTrace
{

bool Init(const GlesContext &) { return false; }
void Shutdown(const GlesTraceSessionSummary &) {}

void OnSceneBegin(GlesDevice9 *, const char *, const char *) {}
void OnSceneEnd(GlesDevice9 *) {}
void OnFrameBegin(GlesDevice9 *) {}
void OnFrameEnd(GlesDevice9 *, double, double) {}
void OnPassBegin(GlesDevice9 *, const char *, const GlesProgram &, GLuint) {}
void OnPassEnd(GlesDevice9 *, const char *, uint64_t, uint64_t, double, double) {}
void OnDrawBegin(GlesDevice9 *, const PosixDevice9::DrawCall &, const GlesProgram &,
                 uint32_t, const GlesShaders::Layout &, GLuint, GLuint, uint32_t, int, uint32_t) {}
void OnDrawEnd(GlesDevice9 *, const PosixDevice9::DrawCall &, const GlesProgram &,
               GlesTraceDrawEvent::Result, const std::string &, GLenum) {}

void OnTextureCreate(GlesResources *, PosixImage &, const Gles_Owner &, GLuint, const std::string &) {}
void OnTextureUpload(GlesResources *, PosixImage &, GLuint, uint64_t, bool, const std::string &) {}
void OnTextureDelete(GlesResources *, const PosixImage *, GLuint) {}
void OnTextureBind(GlesResources *, GLuint, uint32_t, const Gles_Owner &) {}
void OnTextureCacheHit(GlesResources *, GLuint) {}
void OnTextureCacheMiss(GlesResources *, const PosixImage *) {}

void OnBufferCreate(GlesResources *, PosixBufferStorage &, GLenum, GLuint, GLenum) {}
void OnBufferUpload(GlesResources *, PosixBufferStorage &, GLenum, GLuint, uint64_t, bool, const std::string &) {}
void OnBufferSubUpload(GlesResources *, PosixBufferStorage &, GLenum, GLuint, uint64_t) {}
void OnBufferDelete(GlesResources *, const PosixBufferStorage *, GLuint) {}
void OnBufferBind(GlesResources *, GLenum, GLuint) {}
void OnBufferValidationFailed(GlesResources *, const PosixBufferStorage *, const std::string &) {}

void OnShaderCompileStart(GlesShaders *, GLenum, const std::string &, const std::string &) {}
void OnShaderCompileResult(GlesShaders *, GLenum, GLuint, const std::string &, bool, const std::string &) {}
void OnProgramLinkStart(GlesShaders *, const std::string &, const std::string &, const std::string &) {}
void OnProgramLinkResult(GlesShaders *, GLuint, const std::string &, bool, const std::string &) {}
void OnProgramBind(GlesShaders *, const GlesProgram &) {}
void OnProgramUnbind(GlesShaders *, GLuint) {}
void OnUniformUpdate(GlesShaders *, GLuint, const std::string &, int32_t, bool, const std::string &) {}
void OnSamplerAssign(GlesShaders *, GLuint, const std::string &, int32_t, uint32_t) {}
void OnFallbackSelected(GlesShaders *, const std::string &, const std::string &) {}
void OnUnsupportedFeature(GlesShaders *, const std::string &) {}

void OnSamplerBind(GlesState *, GLuint, uint32_t,
                   GLint, GLint, GLint, GLint, GLint, GLfloat, GLfloat, bool, const GLfloat[4]) {}
void OnFramebufferBindState(GlesState *, GLuint) {}
void OnBufferBindState(GlesState *, GLenum, GLuint) {}
void OnStateSnapshot(GlesState *, const char *) {}

void OnFramebufferCreate(GlesResources *, IDirect3DSurface9 *, IDirect3DSurface9 *, unsigned, unsigned, GLuint, const std::string &) {}
void OnFramebufferBind(GlesResources *, GLuint, unsigned, unsigned) {}
void OnFramebufferDelete(GlesResources *, GLuint) {}
void OnFramebufferCompletenessCheck(GlesResources *, GLuint, GLenum, unsigned, unsigned) {}
void OnFramebufferClear(GlesDevice9 *, GLuint, const float[4], float, uint32_t) {}
void OnFramebufferBlit(GlesDevice9 *, GLuint, GLuint, unsigned, unsigned, unsigned, unsigned) {}

void OnGpuError(GlesDevice9 *, const char *, GLenum, const std::string &) {}
void ReportAnomaly(GlesDevice9 *, GlesTraceErrorEvent::Severity, const std::string &,
                   const std::string &, uint32_t, const std::vector<uint64_t> &,
                   const std::string &, const std::string &, const std::string &, const std::string &) {}

void OnTerrainMapInfo(GlesDevice9 *, uint32_t, uint32_t, uint32_t) {}
void OnTerrainTileWindow(GlesDevice9 *, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t) {}
void OnTerrainTileVisibility(GlesDevice9 *, int32_t, int32_t, bool, const char *) {}
void OnTerrainTileGeometry(GlesDevice9 *, int32_t, int32_t, uint32_t, uint32_t, const float[2], const float[2]) {}
void OnTerrainAtlasInfo(GlesDevice9 *, uint32_t, uint32_t, GLenum, uint32_t, const std::string &) {}
void OnTerrainAtlasUpload(GlesDevice9 *, GLuint, uint64_t, bool) {}
void OnTerrainShaderSelect(GlesDevice9 *, GLuint, const std::string &) {}
void OnTerrainTextureBindings(GlesDevice9 *, GLuint, GLuint, GLuint, GLuint) {}
void OnTerrainDrawResult(GlesDevice9 *, int32_t, int32_t, GlesTraceTerrainEvent::DrawResult, const std::string &, GLuint, bool, bool) {}
void OnTerrainReadback(GlesDevice9 *, const std::vector<uint8_t> &, uint32_t, uint32_t, GLenum, const std::string &) {}

GlesTraceEventHeader MakeHeader(const char *) { return GlesTraceEventHeader(); }

} // namespace GlesTrace
