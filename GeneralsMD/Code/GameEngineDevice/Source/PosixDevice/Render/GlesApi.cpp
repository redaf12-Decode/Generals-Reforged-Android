// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GLES entry points, loaded through SDL.  See GlesApi.h.

#include "GlesApi.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <string.h>

namespace {

GlesApi s_api;
bool s_loaded = false;

template <class T>
bool load_one(T &slot, const char *name)
{
        slot = reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
        return slot != NULL;
}

} // namespace

bool GlesApi_Load(GlesApi &api, char *error, size_t error_size)
{
        memset(&api, 0, sizeof(api));
        const char *missing = NULL;
        // The renderer cannot run without these; each is used on the normal path.
        #define GLES_REQUIRED(field, name) do { if (!load_one(api.field, name)) { missing = name; goto failed; } } while (0)
        #define GLES_OPTIONAL(field, name) load_one(api.field, name)

        GLES_REQUIRED(GetIntegerv, "glGetIntegerv");
        GLES_REQUIRED(GetString, "glGetString");
        GLES_REQUIRED(GetError, "glGetError");
        GLES_REQUIRED(Enable, "glEnable");
        GLES_REQUIRED(Disable, "glDisable");
        GLES_REQUIRED(BlendFuncSeparate, "glBlendFuncSeparate");
        GLES_REQUIRED(BlendEquationSeparate, "glBlendEquationSeparate");
        GLES_REQUIRED(BlendColor, "glBlendColor");
        GLES_REQUIRED(ColorMask, "glColorMask");
        GLES_REQUIRED(DepthFunc, "glDepthFunc");
        GLES_REQUIRED(DepthMask, "glDepthMask");
        GLES_REQUIRED(DepthRangef, "glDepthRangef");
        GLES_REQUIRED(CullFace, "glCullFace");
        GLES_REQUIRED(FrontFace, "glFrontFace");
        GLES_REQUIRED(PolygonOffset, "glPolygonOffset");
        GLES_REQUIRED(Scissor, "glScissor");
        GLES_REQUIRED(Viewport, "glViewport");
        GLES_REQUIRED(StencilFuncSeparate, "glStencilFuncSeparate");
        GLES_REQUIRED(StencilOpSeparate, "glStencilOpSeparate");
        GLES_REQUIRED(StencilMaskSeparate, "glStencilMaskSeparate");
        GLES_REQUIRED(PixelStorei, "glPixelStorei");

        GLES_REQUIRED(Clear, "glClear");
        GLES_REQUIRED(ClearColor, "glClearColor");
        GLES_REQUIRED(ClearDepthf, "glClearDepthf");
        GLES_REQUIRED(ClearStencil, "glClearStencil");
        GLES_REQUIRED(ReadPixels, "glReadPixels");
        GLES_REQUIRED(Finish, "glFinish");
        GLES_REQUIRED(Flush, "glFlush");

        GLES_REQUIRED(CreateShader, "glCreateShader");
        GLES_REQUIRED(ShaderSource, "glShaderSource");
        GLES_REQUIRED(CompileShader, "glCompileShader");
        GLES_REQUIRED(GetShaderiv, "glGetShaderiv");
        GLES_REQUIRED(GetShaderInfoLog, "glGetShaderInfoLog");
        GLES_REQUIRED(DeleteShader, "glDeleteShader");
        GLES_REQUIRED(CreateProgram, "glCreateProgram");
        GLES_REQUIRED(AttachShader, "glAttachShader");
        GLES_REQUIRED(LinkProgram, "glLinkProgram");
        GLES_REQUIRED(GetProgramiv, "glGetProgramiv");
        GLES_REQUIRED(GetProgramInfoLog, "glGetProgramInfoLog");
        GLES_REQUIRED(DeleteProgram, "glDeleteProgram");
        GLES_REQUIRED(UseProgram, "glUseProgram");
        GLES_REQUIRED(GetAttribLocation, "glGetAttribLocation");
        GLES_REQUIRED(GetUniformLocation, "glGetUniformLocation");
        GLES_REQUIRED(GetUniformBlockIndex, "glGetUniformBlockIndex");
        GLES_REQUIRED(UniformBlockBinding, "glUniformBlockBinding");
        GLES_REQUIRED(GetActiveUniformBlockiv, "glGetActiveUniformBlockiv");
        GLES_REQUIRED(GetActiveUniformBlockName, "glGetActiveUniformBlockName");
        GLES_REQUIRED(GetActiveUniform, "glGetActiveUniform");
        GLES_REQUIRED(GetActiveAttrib, "glGetActiveAttrib");
        GLES_REQUIRED(Uniform1i, "glUniform1i");
        GLES_REQUIRED(Uniform1f, "glUniform1f");
        GLES_REQUIRED(Uniform2f, "glUniform2f");
        GLES_REQUIRED(Uniform3f, "glUniform3f");
        GLES_REQUIRED(Uniform4f, "glUniform4f");
        GLES_REQUIRED(Uniform4fv, "glUniform4fv");

        GLES_REQUIRED(GenBuffers, "glGenBuffers");
        GLES_REQUIRED(BindBuffer, "glBindBuffer");
        GLES_REQUIRED(BufferData, "glBufferData");
        GLES_REQUIRED(BufferSubData, "glBufferSubData");
        GLES_REQUIRED(DeleteBuffers, "glDeleteBuffers");
        GLES_REQUIRED(BindBufferBase, "glBindBufferBase");
        GLES_REQUIRED(EnableVertexAttribArray, "glEnableVertexAttribArray");
        GLES_REQUIRED(DisableVertexAttribArray, "glDisableVertexAttribArray");
        GLES_REQUIRED(VertexAttribPointer, "glVertexAttribPointer");
        GLES_REQUIRED(VertexAttribIPointer, "glVertexAttribIPointer");

        GLES_REQUIRED(GenTextures, "glGenTextures");
        GLES_REQUIRED(BindTexture, "glBindTexture");
        GLES_REQUIRED(ActiveTexture, "glActiveTexture");
        GLES_REQUIRED(TexImage2D, "glTexImage2D");
        GLES_REQUIRED(TexSubImage2D, "glTexSubImage2D");
        GLES_REQUIRED(CompressedTexImage2D, "glCompressedTexImage2D");
        GLES_REQUIRED(TexParameteri, "glTexParameteri");
        GLES_REQUIRED(DeleteTextures, "glDeleteTextures");
        GLES_REQUIRED(GenerateMipmap, "glGenerateMipmap");
        GLES_REQUIRED(GenSamplers, "glGenSamplers");
        GLES_REQUIRED(DeleteSamplers, "glDeleteSamplers");
        GLES_REQUIRED(BindSampler, "glBindSampler");
        GLES_REQUIRED(SamplerParameteri, "glSamplerParameteri");
        GLES_REQUIRED(SamplerParameterf, "glSamplerParameterf");

        GLES_REQUIRED(GenFramebuffers, "glGenFramebuffers");
        GLES_REQUIRED(BindFramebuffer, "glBindFramebuffer");
        GLES_REQUIRED(FramebufferTexture2D, "glFramebufferTexture2D");
        GLES_REQUIRED(CheckFramebufferStatus, "glCheckFramebufferStatus");
        GLES_REQUIRED(DeleteFramebuffers, "glDeleteFramebuffers");
        GLES_REQUIRED(DrawBuffers, "glDrawBuffers");
        GLES_REQUIRED(GenRenderbuffers, "glGenRenderbuffers");
        GLES_REQUIRED(BindRenderbuffer, "glBindRenderbuffer");
        GLES_REQUIRED(RenderbufferStorage, "glRenderbufferStorage");
        GLES_REQUIRED(FramebufferRenderbuffer, "glFramebufferRenderbuffer");
        GLES_REQUIRED(DeleteRenderbuffers, "glDeleteRenderbuffers");

        // glBlitFramebuffer is core in GLES 3.0 and this renderer requires GLES 3.1; Present and
        // StretchRect call it directly when a frame/target is scaled.
        GLES_REQUIRED(BlitFramebuffer, "glBlitFramebuffer");
        GLES_REQUIRED(DrawArrays, "glDrawArrays");
        GLES_REQUIRED(DrawElements, "glDrawElements");

        GLES_OPTIONAL(DrawElementsBaseVertex, "glDrawElementsBaseVertex");
        GLES_OPTIONAL(TexParameterfv, "glTexParameterfv");

        #undef GLES_REQUIRED
        #undef GLES_OPTIONAL

        api.HasAnisotropy = NULL;
        s_api = api;
        s_loaded = true;
        return true;

failed:
        if (error != NULL && error_size > 0) {
                snprintf(error, error_size, "the GLES driver does not export %s", missing != NULL ? missing : "a required function");
        }
        memset(&api, 0, sizeof(api));
        return false;
}

GlesApi &Gles_Api()
{
        return s_api;
}
