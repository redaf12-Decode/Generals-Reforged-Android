// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The GLES device capability record and its report.
**
** Gles_Capabilities_Query reads the context once, after it is current.  The decision about what a
** value means is in Gles_Capabilities_Derive, which takes a plain raw record and includes no GL
** call, so the extension/format rules can be tested on a host.  In particular:
**
**   - S3TC is claimed only when glCompressedTexImage2D exists, the extension is present AND the
**     driver lists the DXT formats in GL_COMPRESSED_TEXTURE_FORMATS.
**   - Anisotropy is claimed only when the extension is present, the sampler entry point exists and
**     GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT is greater than 1.
**   - glDrawElementsBaseVertex is claimed only when the entry point exists; GlesDevice9 has a CPU
**     fallback when it does not.
*/

#pragma once

#ifndef GLESCAPABILITIES_H
#define GLESCAPABILITIES_H

#include "GlesApi.h"

#include <stddef.h>
#include <string>
#include <vector>

struct GlesCapabilityRaw
{
        int Major;
        int Minor;
        std::string Vendor;
        std::string Renderer;
        std::string Version;
        std::string ShadingLanguage;

        int MaxTextureSize;
        int MaxCubeMapTextureSize;
        int MaxVertexAttribs;
        int MaxUniformBlockSize;
        int MaxUniformBufferBindings;
        int MaxTextureImageUnits;
        int MaxVertexTextureImageUnits;
        int MaxCombinedTextureImageUnits;
        int MaxDrawBuffers;
        int MaxRenderbufferSize;
        int MaxSamples;
        int MaxAnisotropy;
        int DepthBits;
        int StencilBits;
        int Samples;

        bool HasCompressedTexImage2D;
        bool HasDrawElementsBaseVertex;
        bool HasTexParameterfv;
        bool HasSamplerParameterf;
        bool HasSamplerParameterfv;

        std::string Extensions;
        std::vector<unsigned> CompressedFormats;
};

struct GlesCapabilities
{
        int Major;
        int Minor;
        std::string Vendor;
        std::string Renderer;
        std::string Version;
        std::string ShadingLanguage;

        int MaxTextureSize;
        int MaxCubeMapTextureSize;
        int MaxVertexAttribs;
        int MaxUniformBlockSize;
        int MaxUniformBufferBindings;
        int MaxTextureImageUnits;
        int MaxVertexTextureImageUnits;
        int MaxCombinedTextureImageUnits;
        int MaxDrawBuffers;
        int MaxRenderbufferSize;
        int MaxSamples;
        int MaxAnisotropy;
        int DepthBits;
        int StencilBits;
        int Samples;

        bool Depth16;
        bool Depth24;
        bool Depth24Stencil8;
        bool S3TC;
        bool Anisotropy;
        bool DrawElementsBaseVertex;
        bool TexParameterfv;
        bool BorderClamp;
        bool RequiredEntryPointsPresent;

        std::string Extensions;
        std::vector<unsigned> CompressedFormats;
};

/// Turns the raw values into the capability decisions.  No GL calls; host-testable.
void Gles_Capabilities_Derive(const GlesCapabilityRaw &raw, GlesCapabilities &out);

/// Reads the current context.  False with a reason when a required query entry point is missing or
/// the driver returns no identity string.
bool Gles_Capabilities_Query(const GlesApi &api, GlesCapabilities &out, std::string &refusal);

/// The full multi-line report used by the graphics probe and the startup log.
std::string Gles_Capability_Report(const GlesCapabilities &caps);

/// One line suitable for a log.
std::string Gles_Capability_Line(const GlesCapabilities &caps);

#endif // GLESCAPABILITIES_H
