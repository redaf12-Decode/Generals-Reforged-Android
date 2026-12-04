// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#include "GlesCapabilities.h"

#include "GlesApiRequirements.h"

#include <stdio.h>
#include <string.h>

namespace {

bool has_extension(const std::string &list, const char *name)
{
        if (name == NULL || name[0] == '\0') {
                return false;
        }
        const size_t length = strlen(name);
        size_t start = 0;
        while (start < list.size()) {
                size_t end = list.find(' ', start);
                if (end == std::string::npos) {
                        end = list.size();
                }
                if (end - start == length && list.compare(start, length, name) == 0) {
                        return true;
                }
                start = end + 1;
        }
        return false;
}

bool has_compressed_format(const std::vector<unsigned> &formats, unsigned format)
{
        for (size_t i = 0; i < formats.size(); ++i) {
                if (formats[i] == format) {
                        return true;
                }
        }
        return false;
}

std::string string_or_empty(const GLubyte *text)
{
        return text != NULL ? std::string(reinterpret_cast<const char *>(text)) : std::string();
}

const char *yes_no(bool value)
{
        return value ? "yes" : "no";
}

} // namespace

void Gles_Capabilities_Derive(const GlesCapabilityRaw &raw, GlesCapabilities &out)
{
        out = GlesCapabilities();
        out.Major = raw.Major;
        out.Minor = raw.Minor;
        out.Vendor = raw.Vendor;
        out.Renderer = raw.Renderer;
        out.Version = raw.Version;
        out.ShadingLanguage = raw.ShadingLanguage;
        out.MaxTextureSize = raw.MaxTextureSize;
        out.MaxCubeMapTextureSize = raw.MaxCubeMapTextureSize;
        out.MaxVertexAttribs = raw.MaxVertexAttribs;
        out.MaxUniformBlockSize = raw.MaxUniformBlockSize;
        out.MaxUniformBufferBindings = raw.MaxUniformBufferBindings;
        out.MaxTextureImageUnits = raw.MaxTextureImageUnits;
        out.MaxVertexTextureImageUnits = raw.MaxVertexTextureImageUnits;
        out.MaxCombinedTextureImageUnits = raw.MaxCombinedTextureImageUnits;
        out.MaxDrawBuffers = raw.MaxDrawBuffers;
        out.MaxRenderbufferSize = raw.MaxRenderbufferSize;
        out.MaxSamples = raw.MaxSamples;
        out.MaxAnisotropy = raw.MaxAnisotropy;
        out.DepthBits = raw.DepthBits;
        out.StencilBits = raw.StencilBits;
        out.Samples = raw.Samples;
        out.Extensions = raw.Extensions;
        out.CompressedFormats = raw.CompressedFormats;

        out.Depth16 = raw.DepthBits >= 16;
        out.Depth24 = raw.DepthBits >= 24;
        out.Depth24Stencil8 = raw.DepthBits >= 24 && raw.StencilBits >= 8;

        const bool s3tc_extension = has_extension(raw.Extensions, "GL_EXT_texture_compression_s3tc");
        const bool dxt_listed = has_compressed_format(raw.CompressedFormats, GL_COMPRESSED_RGB_S3TC_DXT1_EXT)
                || has_compressed_format(raw.CompressedFormats, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT)
                || has_compressed_format(raw.CompressedFormats, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT)
                || has_compressed_format(raw.CompressedFormats, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT);
        // An extension string is not proof: the entry point and a format the driver lists are.
        out.S3TC = raw.HasCompressedTexImage2D && s3tc_extension && dxt_listed;

        // Same rule for anisotropy: the extension, the sampler entry point and a maximum above 1.
        out.Anisotropy = raw.HasSamplerParameterf
                && has_extension(raw.Extensions, "GL_EXT_texture_filter_anisotropic")
                && raw.MaxAnisotropy > 1;

        out.DrawElementsBaseVertex = raw.HasDrawElementsBaseVertex;
        out.TexParameterfv = raw.HasTexParameterfv;
        // Border addressing is an extension: both the clamp enum and glSamplerParameterfv are
        // needed, and the extension string alone is not proof of either.
        out.BorderClamp = raw.HasSamplerParameterfv
                && has_extension(raw.Extensions, "GL_EXT_texture_border_clamp");
        out.RequiredEntryPointsPresent = false;
}

bool Gles_Capabilities_Query(const GlesApi &api, GlesCapabilities &out, std::string &refusal)
{
        out = GlesCapabilities();
        refusal.clear();
        const char *missing = GlesApi_First_Missing(api);
        if (missing != NULL) {
                refusal = "the GLES table is missing required entry point ";
                refusal += missing;
                return false;
        }
        if (api.GetIntegerv == NULL || api.GetString == NULL) {
                refusal = "the GLES table cannot query capabilities (glGetIntegerv/glGetString)";
                return false;
        }

        GlesCapabilityRaw raw = {};

        GLint major = 0, minor = 0;
        api.GetIntegerv(GL_MAJOR_VERSION, &major);
        api.GetIntegerv(GL_MINOR_VERSION, &minor);
        raw.Vendor = string_or_empty(api.GetString(GL_VENDOR));
        raw.Renderer = string_or_empty(api.GetString(GL_RENDERER));
        raw.Version = string_or_empty(api.GetString(GL_VERSION));
        raw.ShadingLanguage = string_or_empty(api.GetString(GL_SHADING_LANGUAGE_VERSION));
        if (raw.Version.empty()) {
                refusal = "the driver returned no GL_VERSION";
                return false;
        }
        if (major == 0 && minor == 0) {
                // Some early ES 3 drivers return 0 for the integer version; the string is the
                // fallback, never the other way round.
                int parsedMajor = 0, parsedMinor = 0;
                if (sscanf(raw.Version.c_str(), "OpenGL ES %d.%d", &parsedMajor, &parsedMinor) == 2
                        || sscanf(raw.Version.c_str(), "%d.%d", &parsedMajor, &parsedMinor) == 2) {
                        major = parsedMajor;
                        minor = parsedMinor;
                }
        }
        raw.Major = (int)major;
        raw.Minor = (int)minor;

        const struct Query { GLenum Enum; int *Value; } queries[] = {
                { GL_MAX_TEXTURE_SIZE, &raw.MaxTextureSize },
                { GL_MAX_CUBE_MAP_TEXTURE_SIZE, &raw.MaxCubeMapTextureSize },
                { GL_MAX_VERTEX_ATTRIBS, &raw.MaxVertexAttribs },
                { GL_MAX_UNIFORM_BLOCK_SIZE, &raw.MaxUniformBlockSize },
                { GL_MAX_UNIFORM_BUFFER_BINDINGS, &raw.MaxUniformBufferBindings },
                { GL_MAX_TEXTURE_IMAGE_UNITS, &raw.MaxTextureImageUnits },
                { GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, &raw.MaxVertexTextureImageUnits },
                { GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &raw.MaxCombinedTextureImageUnits },
                { GL_MAX_DRAW_BUFFERS, &raw.MaxDrawBuffers },
                { GL_MAX_RENDERBUFFER_SIZE, &raw.MaxRenderbufferSize },
                { GL_MAX_SAMPLES, &raw.MaxSamples },
                { GL_DEPTH_BITS, &raw.DepthBits },
                { GL_STENCIL_BITS, &raw.StencilBits },
                { GL_SAMPLES, &raw.Samples },
        };
        for (size_t i = 0; i < sizeof(queries) / sizeof(queries[0]); ++i) {
                GLint value = 0;
                api.GetIntegerv(queries[i].Enum, &value);
                *queries[i].Value = (int)value;
        }

        raw.HasCompressedTexImage2D = api.CompressedTexImage2D != NULL;
        raw.HasDrawElementsBaseVertex = api.DrawElementsBaseVertex != NULL;
        raw.HasTexParameterfv = api.TexParameterfv != NULL;
        raw.HasSamplerParameterf = api.SamplerParameterf != NULL;
        raw.HasSamplerParameterfv = api.SamplerParameterfv != NULL;

        GLint extensionCount = 0;
        api.GetIntegerv(GL_NUM_EXTENSIONS, &extensionCount);
        if (api.GetStringi != NULL && extensionCount > 0 && extensionCount < 4096) {
                for (GLint i = 0; i < extensionCount; ++i) {
                        const GLubyte *extension = api.GetStringi(GL_EXTENSIONS, (GLuint)i);
                        if (extension == NULL) {
                                continue;
                        }
                        if (!raw.Extensions.empty()) {
                                raw.Extensions += ' ';
                        }
                        raw.Extensions += reinterpret_cast<const char *>(extension);
                }
        } else {
                raw.Extensions = string_or_empty(api.GetString(GL_EXTENSIONS));
        }

        GLint compressedCount = 0;
        api.GetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &compressedCount);
        if (compressedCount > 0 && compressedCount <= 256) {
                std::vector<GLint> formats((size_t)compressedCount, 0);
                api.GetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, &formats[0]);
                for (size_t i = 0; i < formats.size(); ++i) {
                        if (formats[i] > 0) {
                                raw.CompressedFormats.push_back((unsigned)formats[i]);
                        }
                }
        }

        if (has_extension(raw.Extensions, "GL_EXT_texture_filter_anisotropic")) {
                GLint maximum = 0;
                api.GetIntegerv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maximum);
                raw.MaxAnisotropy = (int)maximum;
        }

        Gles_Capabilities_Derive(raw, out);
        out.RequiredEntryPointsPresent = true;
        return true;
}

std::string Gles_Capability_Line(const GlesCapabilities &caps)
{
        char line[512];
        snprintf(line, sizeof(line),
                "GLES %d.%d, %s / %s (%s), GLSL %s, texture=%d attribs=%d ubo=%d bindings=%d"
                " units=%d vertex_units=%d draw_buffers=%d depth=%d stencil=%d samples=%d"
                " s3tc=%s anisotropy=%s border_clamp=%s base_vertex=%s",
                caps.Major, caps.Minor, caps.Vendor.c_str(), caps.Renderer.c_str(), caps.Version.c_str(),
                caps.ShadingLanguage.c_str(), caps.MaxTextureSize, caps.MaxVertexAttribs,
                caps.MaxUniformBlockSize, caps.MaxUniformBufferBindings, caps.MaxTextureImageUnits,
                caps.MaxVertexTextureImageUnits, caps.MaxDrawBuffers, caps.DepthBits, caps.StencilBits,
                caps.Samples, yes_no(caps.S3TC), yes_no(caps.Anisotropy), yes_no(caps.BorderClamp),
                yes_no(caps.DrawElementsBaseVertex));
        return std::string(line);
}

std::string Gles_Capability_Report(const GlesCapabilities &caps)
{
        char line[512];
        std::string report;
        report += "GLES device capabilities\n";
        snprintf(line, sizeof(line), "  version: %d.%d\n", caps.Major, caps.Minor);
        report += line;
        report += "  GL_VENDOR: " + caps.Vendor + "\n";
        report += "  GL_RENDERER: " + caps.Renderer + "\n";
        report += "  GL_VERSION: " + caps.Version + "\n";
        report += "  GL_SHADING_LANGUAGE_VERSION: " + caps.ShadingLanguage + "\n";
        snprintf(line, sizeof(line),
                "  texture=%d cube=%d attribs=%d uniform_block=%d uniform_bindings=%d\n",
                caps.MaxTextureSize, caps.MaxCubeMapTextureSize, caps.MaxVertexAttribs,
                caps.MaxUniformBlockSize, caps.MaxUniformBufferBindings);
        report += line;
        snprintf(line, sizeof(line),
                "  texture_units=%d vertex_texture_units=%d combined_texture_units=%d draw_buffers=%d"
                " renderbuffer=%d samples=%d\n",
                caps.MaxTextureImageUnits, caps.MaxVertexTextureImageUnits,
                caps.MaxCombinedTextureImageUnits, caps.MaxDrawBuffers, caps.MaxRenderbufferSize,
                caps.MaxSamples);
        report += line;
        snprintf(line, sizeof(line),
                "  depth_bits=%d stencil_bits=%d samples=%d depth16=%s depth24=%s depth24_stencil8=%s\n",
                caps.DepthBits, caps.StencilBits, caps.Samples, yes_no(caps.Depth16),
                yes_no(caps.Depth24), yes_no(caps.Depth24Stencil8));
        report += line;
        snprintf(line, sizeof(line),
                "  s3tc=%s anisotropy=%s max_anisotropy=%d border_clamp=%s base_vertex=%s"
                " tex_parameterfv=%s required_entry_points=%s compressed_formats=%u\n",
                yes_no(caps.S3TC), yes_no(caps.Anisotropy), caps.MaxAnisotropy, yes_no(caps.BorderClamp),
                yes_no(caps.DrawElementsBaseVertex), yes_no(caps.TexParameterfv),
                yes_no(caps.RequiredEntryPointsPresent), (unsigned)caps.CompressedFormats.size());
        report += line;
        if (!caps.CompressedFormats.empty()) {
                report += "  compressed formats:";
                for (size_t i = 0; i < caps.CompressedFormats.size(); ++i) {
                        snprintf(line, sizeof(line), " 0x%04x", caps.CompressedFormats[i]);
                        report += line;
                }
                report += "\n";
        }
        report += "  extensions: " + caps.Extensions + "\n";
        return report;
}
