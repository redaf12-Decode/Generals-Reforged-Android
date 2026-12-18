// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** A self-contained OpenGL ES 3.1 surface for the GLES backend.
**
** SDL owns the window, the EGL display/surface and the context (SDL_GL_CreateContext); this header
** only declares the slice of GLES the renderer calls and loads those entry points through
** SDL_GL_GetProcAddress after the context is current.  Nothing here includes a GLES/EGL header: the
** Android build links the platform's libGLESv2/libEGL through SDL, and the desktop build has no GL
** headers at all, so a fixed, checked table is both portable and deliberate.  A function the driver
** does not export stays NULL and every caller treats that as "this operation is unavailable",
** never as success.
**
** The names are GLES's own (glClear, GLenum, ...).  They are confined to the GLES files; the D3D9
** side never sees them.
*/

#pragma once

#ifndef GLESAPI_H
#define GLESAPI_H

#include <stddef.h>
#include <stdint.h>

typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef float GLfloat;
typedef unsigned int GLbitfield;
typedef char GLchar;
typedef unsigned char GLubyte;
typedef ptrdiff_t GLintptr;
typedef ptrdiff_t GLsizeiptr;
typedef void GLvoid;
typedef struct __GLsync *GLsync;
typedef unsigned long long GLuint64;

// --- enums used by the renderer ---------------------------------------------------------------
#define GL_FALSE 0
#define GL_TRUE 1
#define GL_NO_ERROR 0
#define GL_ZERO 0
#define GL_ONE 1
#define GL_NONE 0
#define GL_TRIANGLES 0x0004
#define GL_TRIANGLE_STRIP 0x0005
#define GL_TRIANGLE_FAN 0x0006
#define GL_LINES 0x0001
#define GL_LINE_STRIP 0x0003
#define GL_POINTS 0x0000

#define GL_DEPTH_BUFFER_BIT 0x00000100
#define GL_STENCIL_BUFFER_BIT 0x00000400
#define GL_COLOR_BUFFER_BIT 0x00004000

#define GL_NEVER 0x0200
#define GL_LESS 0x0201
#define GL_EQUAL 0x0202
#define GL_LEQUAL 0x0203
#define GL_GREATER 0x0204
#define GL_NOTEQUAL 0x0205
#define GL_GEQUAL 0x0206
#define GL_ALWAYS 0x0207

#define GL_SRC_COLOR 0x0300
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_DST_ALPHA 0x0304
#define GL_ONE_MINUS_DST_ALPHA 0x0305
#define GL_DST_COLOR 0x0306
#define GL_ONE_MINUS_DST_COLOR 0x0307
#define GL_SRC_ALPHA_SATURATE 0x0308
#define GL_CONSTANT_COLOR 0x8001
#define GL_ONE_MINUS_CONSTANT_COLOR 0x8002
#define GL_CONSTANT_ALPHA 0x8003
#define GL_ONE_MINUS_CONSTANT_ALPHA 0x8004

#define GL_FUNC_ADD 0x8006
#define GL_FUNC_SUBTRACT 0x800A
#define GL_FUNC_REVERSE_SUBTRACT 0x800B
#define GL_MIN 0x8007
#define GL_MAX 0x8008

#define GL_CW 0x0900
#define GL_CCW 0x0901
#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_FRONT_AND_BACK 0x0408
#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_STENCIL_TEST 0x0B90
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_POLYGON_OFFSET_FILL 0x8037
#define GL_DITHER 0x0BD0
#define GL_SAMPLE_ALPHA_TO_COVERAGE 0x809E
#define GL_SAMPLE_COVERAGE 0x80A0

#define GL_KEEP 0x1E00
#define GL_REPLACE 0x1E01
#define GL_INCR 0x1E02
#define GL_DECR 0x1E03
#define GL_INVERT 0x150A
#define GL_INCR_WRAP 0x8507
#define GL_DECR_WRAP 0x8508

#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_NEAREST_MIPMAP_NEAREST 0x2700
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_NEAREST_MIPMAP_LINEAR 0x2702
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_TEXTURE_WRAP_R 0x8072
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_MIRRORED_REPEAT 0x8370
#define GL_TEXTURE_BORDER_COLOR 0x1004
#define GL_TEXTURE_COMPARE_MODE 0x884C
#define GL_TEXTURE_COMPARE_FUNC 0x884D
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_TEXTURE_MIN_LOD 0x813A
#define GL_TEXTURE_MAX_LOD 0x813B
#define GL_TEXTURE_LOD_BIAS 0x8501

#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_3D 0x806F
#define GL_TEXTURE_CUBE_MAP 0x8513
#define GL_TEXTURE_CUBE_MAP_POSITIVE_X 0x8515
#define GL_TEXTURE0 0x84C0

#define GL_TEXTURE_MAX_LEVEL 0x813D
#define GL_TEXTURE_SWIZZLE_R 0x8E42
#define GL_TEXTURE_SWIZZLE_G 0x8E43
#define GL_TEXTURE_SWIZZLE_B 0x8E44
#define GL_TEXTURE_SWIZZLE_A 0x8E45
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_VIEWPORT 0x0BA2
#define GL_RED_BITS 0x0D52
#define GL_GREEN_BITS 0x0D53
#define GL_BLUE_BITS 0x0D54
#define GL_ALPHA_BITS 0x0D55

#define GL_RGBA 0x1908
#define GL_RGB 0x1907
#define GL_BGRA 0x80E1
#define GL_BGRA_EXT 0x80E1
#define GL_RGBA8 0x8058
#define GL_RGB8 0x8051
#define GL_RGB5_A1 0x8057
#define GL_RGB565 0x8D62
#define GL_RGBA4 0x8056
#define GL_R8 0x8229
#define GL_RG 0x8227
#define GL_RG8 0x822B
#define GL_GREEN 0x1904
#define GL_BLUE 0x1905
#define GL_ALPHA 0x1906
#define GL_R16F 0x822D
#define GL_RG16F 0x822F
#define GL_RGBA16F 0x881A
#define GL_RGB16F 0x881B
#define GL_R32F 0x822E
#define GL_RGBA32F 0x8814
#define GL_DEPTH_COMPONENT16 0x81A5
#define GL_DEPTH_COMPONENT24 0x81A6
#define GL_DEPTH_COMPONENT32F 0x8CAC
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_DEPTH_STENCIL 0x84F9
#define GL_UNSIGNED_INT_24_8 0x84FA
#define GL_FLOAT 0x1406
#define GL_HALF_FLOAT 0x140B
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_INT 0x1405
#define GL_BYTE 0x1400
#define GL_SHORT 0x1402
#define GL_INT 0x1404
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_UNSIGNED_INT_2_10_10_10_REV 0x8368

#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3

#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_UNIFORM_BUFFER 0x8A11
#define GL_STATIC_DRAW 0x88E4
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_STREAM_DRAW 0x88E0
#define GL_MAP_WRITE_BIT 0x0002
#define GL_MAP_INVALIDATE_RANGE_BIT 0x0004
#define GL_MAP_INVALIDATE_BUFFER_BIT 0x0008
#define GL_MAP_UNSYNCHRONIZED_BIT 0x0020
#define GL_MAP_PERSISTENT_BIT_EXT 0x0040
#define GL_MAP_COHERENT_BIT_EXT 0x0080
#define GL_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#define GL_SYNC_FLUSH_COMMANDS_BIT 0x00000001
#define GL_ALREADY_SIGNALED 0x911A
#define GL_TIMEOUT_EXPIRED 0x911B
#define GL_CONDITION_SATISFIED 0x911C
#define GL_WAIT_FAILED 0x911D
#define GL_PROGRAM_BINARY_RETRIEVABLE_HINT 0x8257
#define GL_PROGRAM_BINARY_LENGTH 0x8741
#define GL_NUM_PROGRAM_BINARY_FORMATS 0x87FE
#define GL_DEPTH 0x1801
#define GL_STENCIL 0x1802

#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_ACTIVE_UNIFORMS 0x8B86
#define GL_ACTIVE_ATTRIBUTES 0x8B89
#define GL_ACTIVE_UNIFORM_BLOCKS 0x8A36
#define GL_UNIFORM_BLOCK_DATA_SIZE 0x8A40
#define GL_INVALID_INDEX 0xFFFFFFFFu
#define GL_SAMPLER_2D 0x8B5E
#define GL_FLOAT_VEC2 0x8B50
#define GL_FLOAT_VEC3 0x8B51
#define GL_FLOAT_VEC4 0x8B52

#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_STENCIL_ATTACHMENT 0x8D20
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_MAX_TEXTURE_SIZE 0x0D33
#define GL_MAX_CUBE_MAP_TEXTURE_SIZE 0x851C
#define GL_MAX_VERTEX_ATTRIBS 0x8869
#define GL_MAX_TEXTURE_IMAGE_UNITS 0x8872
#define GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS 0x8B4C
#define GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS 0x8B4D
#define GL_MAX_RENDERBUFFER_SIZE 0x84E8
#define GL_RED 0x1903
#define GL_MAX_UNIFORM_BLOCK_SIZE 0x8A30
#define GL_MAX_UNIFORM_BUFFER_BINDINGS 0x8A2F
#define GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT 0x8A34
#define GL_MAX_DRAW_BUFFERS 0x8824
#define GL_MAX_SAMPLES 0x8D57
#define GL_SAMPLES 0x80A9
#define GL_DEPTH_BITS 0x0D56
#define GL_STENCIL_BITS 0x0D57
#define GL_NUM_COMPRESSED_TEXTURE_FORMATS 0x86A2
#define GL_COMPRESSED_TEXTURE_FORMATS 0x86A3
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#define GL_CLAMP_TO_BORDER_EXT 0x812D

#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C
#define GL_EXTENSIONS 0x1F03
#define GL_MAJOR_VERSION 0x821B
#define GL_MINOR_VERSION 0x821C
#define GL_NUM_EXTENSIONS 0x821D

#define GL_INVALID_ENUM 0x0500
#define GL_INVALID_VALUE 0x0501
#define GL_INVALID_OPERATION 0x0502
#define GL_OUT_OF_MEMORY 0x0505

#define GL_UNSIGNED_SHORT_4_4_4_4_REV 0x8365
#define GL_UNSIGNED_SHORT_1_5_5_5_REV 0x8366

// --- entry points -----------------------------------------------------------------------------
struct GlesApi
{
        // State
        void (*GetIntegerv)(GLenum, GLint *);
        const GLubyte *(*GetString)(GLenum);
        const GLubyte *(*GetStringi)(GLenum, GLuint);
        GLenum (*GetError)(void);
        void (*Enable)(GLenum);
        void (*Disable)(GLenum);
        void (*BlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);
        void (*BlendEquationSeparate)(GLenum, GLenum);
        void (*BlendColor)(GLfloat, GLfloat, GLfloat, GLfloat);
        void (*ColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
        void (*DepthFunc)(GLenum);
        void (*DepthMask)(GLboolean);
        void (*DepthRangef)(GLfloat, GLfloat);
        void (*CullFace)(GLenum);
        void (*FrontFace)(GLenum);
        void (*PolygonOffset)(GLfloat, GLfloat);
        void (*Scissor)(GLint, GLint, GLsizei, GLsizei);
        void (*Viewport)(GLint, GLint, GLsizei, GLsizei);
        void (*StencilFuncSeparate)(GLenum, GLenum, GLint, GLuint);
        void (*StencilOpSeparate)(GLenum, GLenum, GLenum, GLenum);
        void (*StencilMaskSeparate)(GLenum, GLuint);
        void (*PixelStorei)(GLenum, GLint);

        // Clearing and reading
        void (*Clear)(GLbitfield);
        void (*ClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
        void (*ClearDepthf)(GLfloat);
        void (*ClearStencil)(GLint);
        void (*ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
        void (*Finish)(void);
        void (*Flush)(void);

        // Shaders and programs
        GLuint (*CreateShader)(GLenum);
        void (*ShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
        void (*CompileShader)(GLuint);
        void (*GetShaderiv)(GLuint, GLenum, GLint *);
        void (*GetShaderInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
        void (*DeleteShader)(GLuint);
        GLuint (*CreateProgram)(void);
        void (*AttachShader)(GLuint, GLuint);
        void (*LinkProgram)(GLuint);
        void (*GetProgramiv)(GLuint, GLenum, GLint *);
        void (*GetProgramInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
        void (*DeleteProgram)(GLuint);
        void (*UseProgram)(GLuint);
        GLint (*GetAttribLocation)(GLuint, const GLchar *);
        GLint (*GetUniformLocation)(GLuint, const GLchar *);
        GLuint (*GetUniformBlockIndex)(GLuint, const GLchar *);
        void (*UniformBlockBinding)(GLuint, GLuint, GLuint);
        void (*GetActiveUniformBlockiv)(GLuint, GLuint, GLenum, GLint *);
        void (*GetActiveUniformBlockName)(GLuint, GLuint, GLsizei, GLsizei *, GLchar *);
        void (*GetActiveUniform)(GLuint, GLuint, GLsizei, GLsizei *, GLint *, GLenum *, GLchar *);
        void (*GetActiveAttrib)(GLuint, GLuint, GLsizei, GLsizei *, GLint *, GLenum *, GLchar *);
        void (*Uniform1i)(GLint, GLint);
        void (*Uniform1f)(GLint, GLfloat);
        void (*Uniform2f)(GLint, GLfloat, GLfloat);
        void (*Uniform3f)(GLint, GLfloat, GLfloat, GLfloat);
        void (*Uniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
        void (*Uniform4fv)(GLint, GLsizei, const GLfloat *);

        // Buffers
        void (*GenBuffers)(GLsizei, GLuint *);
        void (*BindBuffer)(GLenum, GLuint);
        void (*BufferData)(GLenum, GLsizeiptr, const void *, GLenum);
        void (*BufferSubData)(GLenum, GLintptr, GLsizeiptr, const void *);
        void (*DeleteBuffers)(GLsizei, const GLuint *);
        void (*BindBufferBase)(GLenum, GLuint, GLuint);
        // ES 3.0 core, loaded as optional: the streaming paths fall back to glBufferData/SubData when
        // a driver does not export them.  glMapBufferRange with GL_MAP_UNSYNCHRONIZED_BIT is the GL
        // spelling of D3DLOCK_NOOVERWRITE; glBindBufferRange lets one ring buffer feed every draw's
        // constant block.
        void *(*MapBufferRange)(GLenum, GLintptr, GLsizeiptr, GLbitfield);
        GLboolean (*UnmapBuffer)(GLenum);
        void (*BindBufferRange)(GLenum, GLuint, GLuint, GLintptr, GLsizeiptr);
        // Optional: the persistent streaming ring.  glBufferStorageEXT (GL_EXT_buffer_storage) makes
        // an immutable store that stays mapped for its whole life, and the ES 3.0 fences say when the
        // GPU has finished with a part of it.  Without all four the ring is off and the per-buffer
        // upload paths are used.
        void (*BufferStorageEXT)(GLenum, GLsizeiptr, const void *, GLbitfield);
        GLsync (*FenceSync)(GLenum, GLbitfield);
        GLenum (*ClientWaitSync)(GLsync, GLbitfield, GLuint64);
        void (*DeleteSync)(GLsync);
        // ES 3.0 core, loaded as optional.  glInvalidateFramebuffer tells a tiled GPU (Adreno, Mali)
        // that an attachment's contents are not needed after the pass, so the tile memory is not
        // written back to RAM: the depth of the 2376x1080 scene and the default framebuffer's
        // depth/stencil are dead once the frame is presented.  The program-binary entry points let
        // the shader cache skip the driver's compile and link on every launch after the first.
        void (*InvalidateFramebuffer)(GLenum, GLsizei, const GLenum *);
        void (*GetProgramBinary)(GLuint, GLsizei, GLsizei *, GLenum *, void *);
        void (*ProgramBinary)(GLuint, GLenum, const void *, GLsizei);
        void (*ProgramParameteri)(GLuint, GLenum, GLint);

        // Vertex attributes
        void (*EnableVertexAttribArray)(GLuint);
        void (*DisableVertexAttribArray)(GLuint);
        void (*VertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);
        void (*VertexAttribIPointer)(GLuint, GLint, GLenum, GLsizei, const void *);

        // Textures
        void (*GenTextures)(GLsizei, GLuint *);
        void (*BindTexture)(GLenum, GLuint);
        void (*ActiveTexture)(GLenum);
        void (*TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
        void (*TexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);
        void (*CompressedTexImage2D)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *);
        void (*TexParameteri)(GLenum, GLenum, GLint);
        void (*TexParameterfv)(GLenum, GLenum, const GLfloat *);
        void (*DeleteTextures)(GLsizei, const GLuint *);
        void (*GenerateMipmap)(GLenum);

        // Sampler objects: core in GLES 3.0, so every context the renderer asks for has them.  The
        // filters and wrap modes are sampler state, which is what lets two textures share one set and
        // one texture be sampled two ways; a driver that did not export these could not give an ES 3.1
        // context, so they are required rather than optional.
        void (*GenSamplers)(GLsizei, GLuint *);
        void (*DeleteSamplers)(GLsizei, const GLuint *);
        void (*BindSampler)(GLuint, GLuint);
        void (*SamplerParameteri)(GLuint, GLenum, GLint);
        void (*SamplerParameterf)(GLuint, GLenum, GLfloat);
        void (*SamplerParameterfv)(GLuint, GLenum, const GLfloat *);

        // Framebuffers
        void (*GenFramebuffers)(GLsizei, GLuint *);
        void (*BindFramebuffer)(GLenum, GLuint);
        void (*FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
        GLenum (*CheckFramebufferStatus)(GLenum);
        void (*DeleteFramebuffers)(GLsizei, const GLuint *);
        void (*DrawBuffers)(GLsizei, const GLenum *);
        void (*GenRenderbuffers)(GLsizei, GLuint *);
        void (*BindRenderbuffer)(GLenum, GLuint);
        void (*RenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
        void (*FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
        void (*DeleteRenderbuffers)(GLsizei, const GLuint *);

        // Copies between framebuffers (ES 3.0 core; a render-target-to-texture copy stays on the GPU)
        void (*BlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);

        // Draws
        void (*DrawArrays)(GLenum, GLint, GLsizei);
        void (*DrawElements)(GLenum, GLsizei, GLenum, const void *);
        // ES 3.2 / EXT_draw_elements_base_vertex; may be NULL on a 3.1 driver.
        void (*DrawElementsBaseVertex)(GLenum, GLsizei, GLenum, const void *, GLint);

        // Optional: anisotropic filtering (EXT_texture_filter_anisotropic).
        GLboolean (*HasAnisotropy)();
};

/// Loads the entry points from the current GL context.  False (with a reason) if one the renderer
/// cannot do without is missing.  `error` is filled on failure.
bool GlesApi_Load(GlesApi &api, char *error, size_t error_size);

/// The process's one loaded table, valid after GlesApi_Load has succeeded.
GlesApi &Gles_Api();

#endif // GLESAPI_H
