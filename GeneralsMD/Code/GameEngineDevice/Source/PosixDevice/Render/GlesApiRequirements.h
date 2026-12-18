// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The one list of GLES entry points the renderer loads.  GlesApi.cpp expands it to load the table;
** the capability report and the host tests expand it to check that a table is complete.  Keeping
** the names and the required/optional decision in one place is what stops the loader and the
** diagnostics from drifting apart.
*/

#pragma once

#ifndef GLESAPIREQUIREMENTS_H
#define GLESAPIREQUIREMENTS_H

#include "GlesApi.h"

// X(field, GL name)
#define GLES_API_REQUIRED_FUNCTIONS(X) \
        X(GetIntegerv, "glGetIntegerv") \
        X(GetString, "glGetString") \
        X(GetStringi, "glGetStringi") \
        X(GetError, "glGetError") \
        X(Enable, "glEnable") \
        X(Disable, "glDisable") \
        X(BlendFuncSeparate, "glBlendFuncSeparate") \
        X(BlendEquationSeparate, "glBlendEquationSeparate") \
        X(BlendColor, "glBlendColor") \
        X(ColorMask, "glColorMask") \
        X(DepthFunc, "glDepthFunc") \
        X(DepthMask, "glDepthMask") \
        X(DepthRangef, "glDepthRangef") \
        X(CullFace, "glCullFace") \
        X(FrontFace, "glFrontFace") \
        X(PolygonOffset, "glPolygonOffset") \
        X(Scissor, "glScissor") \
        X(Viewport, "glViewport") \
        X(StencilFuncSeparate, "glStencilFuncSeparate") \
        X(StencilOpSeparate, "glStencilOpSeparate") \
        X(StencilMaskSeparate, "glStencilMaskSeparate") \
        X(PixelStorei, "glPixelStorei") \
        X(Clear, "glClear") \
        X(ClearColor, "glClearColor") \
        X(ClearDepthf, "glClearDepthf") \
        X(ClearStencil, "glClearStencil") \
        X(ReadPixels, "glReadPixels") \
        X(Finish, "glFinish") \
        X(Flush, "glFlush") \
        X(CreateShader, "glCreateShader") \
        X(ShaderSource, "glShaderSource") \
        X(CompileShader, "glCompileShader") \
        X(GetShaderiv, "glGetShaderiv") \
        X(GetShaderInfoLog, "glGetShaderInfoLog") \
        X(DeleteShader, "glDeleteShader") \
        X(CreateProgram, "glCreateProgram") \
        X(AttachShader, "glAttachShader") \
        X(LinkProgram, "glLinkProgram") \
        X(GetProgramiv, "glGetProgramiv") \
        X(GetProgramInfoLog, "glGetProgramInfoLog") \
        X(DeleteProgram, "glDeleteProgram") \
        X(UseProgram, "glUseProgram") \
        X(GetAttribLocation, "glGetAttribLocation") \
        X(GetUniformLocation, "glGetUniformLocation") \
        X(GetUniformBlockIndex, "glGetUniformBlockIndex") \
        X(UniformBlockBinding, "glUniformBlockBinding") \
        X(GetActiveUniformBlockiv, "glGetActiveUniformBlockiv") \
        X(GetActiveUniformBlockName, "glGetActiveUniformBlockName") \
        X(GetActiveUniform, "glGetActiveUniform") \
        X(GetActiveAttrib, "glGetActiveAttrib") \
        X(Uniform1i, "glUniform1i") \
        X(Uniform1f, "glUniform1f") \
        X(Uniform2f, "glUniform2f") \
        X(Uniform3f, "glUniform3f") \
        X(Uniform4f, "glUniform4f") \
        X(Uniform4fv, "glUniform4fv") \
        X(GenBuffers, "glGenBuffers") \
        X(BindBuffer, "glBindBuffer") \
        X(BufferData, "glBufferData") \
        X(BufferSubData, "glBufferSubData") \
        X(DeleteBuffers, "glDeleteBuffers") \
        X(BindBufferBase, "glBindBufferBase") \
        X(EnableVertexAttribArray, "glEnableVertexAttribArray") \
        X(DisableVertexAttribArray, "glDisableVertexAttribArray") \
        X(VertexAttribPointer, "glVertexAttribPointer") \
        X(VertexAttribIPointer, "glVertexAttribIPointer") \
        X(GenTextures, "glGenTextures") \
        X(BindTexture, "glBindTexture") \
        X(ActiveTexture, "glActiveTexture") \
        X(TexImage2D, "glTexImage2D") \
        X(TexSubImage2D, "glTexSubImage2D") \
        X(CompressedTexImage2D, "glCompressedTexImage2D") \
        X(TexParameteri, "glTexParameteri") \
        X(DeleteTextures, "glDeleteTextures") \
        X(GenerateMipmap, "glGenerateMipmap") \
        X(GenSamplers, "glGenSamplers") \
        X(DeleteSamplers, "glDeleteSamplers") \
        X(BindSampler, "glBindSampler") \
        X(SamplerParameteri, "glSamplerParameteri") \
        X(SamplerParameterf, "glSamplerParameterf") \
        X(SamplerParameterfv, "glSamplerParameterfv") \
        X(GenFramebuffers, "glGenFramebuffers") \
        X(BindFramebuffer, "glBindFramebuffer") \
        X(FramebufferTexture2D, "glFramebufferTexture2D") \
        X(CheckFramebufferStatus, "glCheckFramebufferStatus") \
        X(DeleteFramebuffers, "glDeleteFramebuffers") \
        X(DrawBuffers, "glDrawBuffers") \
        X(GenRenderbuffers, "glGenRenderbuffers") \
        X(BindRenderbuffer, "glBindRenderbuffer") \
        X(RenderbufferStorage, "glRenderbufferStorage") \
        X(FramebufferRenderbuffer, "glFramebufferRenderbuffer") \
        X(DeleteRenderbuffers, "glDeleteRenderbuffers") \
        X(BlitFramebuffer, "glBlitFramebuffer") \
        X(DrawArrays, "glDrawArrays") \
        X(DrawElements, "glDrawElements")

// Optional on a 3.1 driver.  A NULL slot is a supported state, not an error.
#define GLES_API_OPTIONAL_FUNCTIONS(X) \
        X(DrawElementsBaseVertex, "glDrawElementsBaseVertex") \
        X(TexParameterfv, "glTexParameterfv") \
        X(MapBufferRange, "glMapBufferRange") \
        X(UnmapBuffer, "glUnmapBuffer") \
        X(BindBufferRange, "glBindBufferRange") \
        X(BufferStorageEXT, "glBufferStorageEXT") \
        X(FenceSync, "glFenceSync") \
        X(ClientWaitSync, "glClientWaitSync") \
        X(DeleteSync, "glDeleteSync") \
        X(InvalidateFramebuffer, "glInvalidateFramebuffer") \
        X(GetProgramBinary, "glGetProgramBinary") \
        X(ProgramBinary, "glProgramBinary") \
        X(ProgramParameteri, "glProgramParameteri")

struct GlesApiRequirement
{
        const char *Name;
        bool Required;
        bool (*Present)(const GlesApi &);
};

#define GLES_API_REQUIREMENT(field, name) \
        { name, true, [](const GlesApi &api) -> bool { return api.field != NULL; } },
#define GLES_API_OPTIONAL_REQUIREMENT(field, name) \
        { name, false, [](const GlesApi &api) -> bool { return api.field != NULL; } },

inline const GlesApiRequirement *GlesApi_Requirements(size_t &count)
{
        static const GlesApiRequirement requirements[] = {
                GLES_API_REQUIRED_FUNCTIONS(GLES_API_REQUIREMENT)
                GLES_API_OPTIONAL_FUNCTIONS(GLES_API_OPTIONAL_REQUIREMENT)
        };
        count = sizeof(requirements) / sizeof(requirements[0]);
        return requirements;
}

#undef GLES_API_REQUIREMENT
#undef GLES_API_OPTIONAL_REQUIREMENT

inline const char *GlesApi_First_Missing(const GlesApi &api)
{
        size_t count = 0;
        const GlesApiRequirement *requirements = GlesApi_Requirements(count);
        for (size_t i = 0; i < count; ++i) {
                if (requirements[i].Required && !requirements[i].Present(api)) {
                        return requirements[i].Name;
                }
        }
        return NULL;
}

inline bool GlesApi_Has_Required(const GlesApi &api)
{
        return GlesApi_First_Missing(api) == NULL;
}

#endif // GLESAPIREQUIREMENTS_H
