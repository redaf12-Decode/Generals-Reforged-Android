// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// Host tests for the GLES capability rules and the entry-point requirement table.  The query is
// driven by a fake GlesApi, so no GL context or driver is needed.

#include "GlesApi.h"
#include "GlesApiRequirements.h"
#include "GlesCapabilities.h"
#include "GlesDevicePolicy.h"

#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const char *what)
{
        ++checks;
        if (!condition) {
                ++failures;
                printf("FAIL %s\n", what);
        }
}

const GLint kCompressedFormats[] = {
        GL_COMPRESSED_RGB_S3TC_DXT1_EXT,
        GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,
        GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,
};

const char *kExtensions[] = {
        "GL_EXT_texture_compression_s3tc",
        "GL_EXT_texture_filter_anisotropic",
        "GL_EXT_texture_border_clamp",
};

void fake_get_integer(GLenum name, GLint *value)
{
        switch (name) {
        case GL_MAJOR_VERSION: *value = 3; break;
        case GL_MINOR_VERSION: *value = 1; break;
        case GL_MAX_TEXTURE_SIZE: *value = 16384; break;
        case GL_MAX_CUBE_MAP_TEXTURE_SIZE: *value = 16384; break;
        case GL_MAX_VERTEX_ATTRIBS: *value = 16; break;
        case GL_MAX_UNIFORM_BLOCK_SIZE: *value = 65536; break;
        case GL_MAX_UNIFORM_BUFFER_BINDINGS: *value = 24; break;
        case GL_MAX_TEXTURE_IMAGE_UNITS: *value = 16; break;
        case GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS: *value = 16; break;
        case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS: *value = 32; break;
        case GL_MAX_DRAW_BUFFERS: *value = 4; break;
        case GL_MAX_RENDERBUFFER_SIZE: *value = 16384; break;
        case GL_MAX_SAMPLES: *value = 4; break;
        case GL_DEPTH_BITS: *value = 24; break;
        case GL_STENCIL_BITS: *value = 8; break;
        case GL_SAMPLES: *value = 0; break;
        case GL_NUM_EXTENSIONS: *value = 3; break;
        case GL_NUM_COMPRESSED_TEXTURE_FORMATS: *value = 3; break;
        case GL_COMPRESSED_TEXTURE_FORMATS:
                memcpy(value, kCompressedFormats, sizeof(kCompressedFormats));
                break;
        case GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT: *value = 16; break;
        default: *value = 0; break;
        }
}

const GLubyte *fake_get_string(GLenum name)
{
        switch (name) {
        case GL_VENDOR: return reinterpret_cast<const GLubyte *>("Test Vendor");
        case GL_RENDERER: return reinterpret_cast<const GLubyte *>("Test Renderer");
        case GL_VERSION: return reinterpret_cast<const GLubyte *>("OpenGL ES 3.1 test");
        case GL_SHADING_LANGUAGE_VERSION: return reinterpret_cast<const GLubyte *>("OpenGL ES GLSL ES 3.10");
        case GL_EXTENSIONS:
                return reinterpret_cast<const GLubyte *>(
                        "GL_EXT_texture_compression_s3tc GL_EXT_texture_filter_anisotropic "
                        "GL_EXT_texture_border_clamp");
        default: return NULL;
        }
}

const GLubyte *fake_get_string_i(GLenum name, GLuint index)
{
        if (name == GL_EXTENSIONS && index < 3) {
                return reinterpret_cast<const GLubyte *>(kExtensions[index]);
        }
        return NULL;
}

GLenum fake_get_error()
{
        return GL_NO_ERROR;
}

GlesApi fake_api()
{
        GlesApi api;
        memset(&api, 0x01, sizeof(api));
        api.GetIntegerv = fake_get_integer;
        api.GetString = fake_get_string;
        api.GetStringi = fake_get_string_i;
        api.GetError = fake_get_error;
        return api;
}

GlesCapabilityRaw capable_raw()
{
        GlesCapabilityRaw raw = {};
        raw.Major = 3;
        raw.Minor = 1;
        raw.Vendor = "Test Vendor";
        raw.Renderer = "Test Renderer";
        raw.Version = "OpenGL ES 3.1 test";
        raw.ShadingLanguage = "OpenGL ES GLSL ES 3.10";
        raw.MaxTextureSize = 16384;
        raw.MaxVertexAttribs = 16;
        raw.DepthBits = 24;
        raw.StencilBits = 8;
        raw.MaxAnisotropy = 16;
        raw.HasCompressedTexImage2D = true;
        raw.HasDrawElementsBaseVertex = true;
        raw.HasTexParameterfv = true;
        raw.HasSamplerParameterf = true;
        raw.HasSamplerParameterfv = true;
        raw.Extensions = "GL_EXT_texture_compression_s3tc GL_EXT_texture_filter_anisotropic "
                "GL_EXT_texture_border_clamp";
        raw.CompressedFormats.push_back(GL_COMPRESSED_RGB_S3TC_DXT1_EXT);
        raw.CompressedFormats.push_back(GL_COMPRESSED_RGBA_S3TC_DXT3_EXT);
        raw.CompressedFormats.push_back(GL_COMPRESSED_RGBA_S3TC_DXT5_EXT);
        return raw;
}

} // namespace

int main()
{
        // Derive: a full capability set.
        {
                GlesCapabilities caps;
                Gles_Capabilities_Derive(capable_raw(), caps);
                check(caps.Depth16 && caps.Depth24 && caps.Depth24Stencil8, "depth bits derive");
                check(caps.S3TC, "S3TC requires entry point, extension and a listed DXT format");
                check(caps.Anisotropy, "anisotropy requires extension, sampler entry point and max > 1");
                check(caps.DrawElementsBaseVertex, "base vertex follows the entry point");
                check(caps.TexParameterfv, "tex parameterfv follows the entry point");
                check(caps.BorderClamp, "border clamp requires the extension and glSamplerParameterfv");
                check(caps.MaxTextureSize == 16384, "max texture is copied");
        }

        // Derive: an extension string alone is not a capability.
        {
                GlesCapabilityRaw raw = capable_raw();
                raw.CompressedFormats.clear();
                GlesCapabilities caps;
                Gles_Capabilities_Derive(raw, caps);
                check(!caps.S3TC, "an S3TC extension string without a listed format is not S3TC");
        }
        {
                GlesCapabilityRaw raw = capable_raw();
                raw.HasCompressedTexImage2D = false;
                GlesCapabilities caps;
                Gles_Capabilities_Derive(raw, caps);
                check(!caps.S3TC, "S3TC without glCompressedTexImage2D is not S3TC");
        }
        {
                GlesCapabilityRaw raw = capable_raw();
                raw.MaxAnisotropy = 1;
                GlesCapabilities caps;
                Gles_Capabilities_Derive(raw, caps);
                check(!caps.Anisotropy, "anisotropy with max 1 is not usable");
        }
        {
                GlesCapabilityRaw raw = capable_raw();
                raw.DepthBits = 16;
                raw.StencilBits = 0;
                GlesCapabilities caps;
                Gles_Capabilities_Derive(raw, caps);
                check(caps.Depth16 && !caps.Depth24 && !caps.Depth24Stencil8,
                        "depth 16 is not depth 24 and not depth 24/stencil 8");
        }

        // Query: the fake table returns the full set.
        {
                GlesApi api = fake_api();
                GlesCapabilities caps;
                std::string refusal;
                check(Gles_Capabilities_Query(api, caps, refusal), "query succeeds on a complete fake table");
                check(caps.Major == 3 && caps.Minor == 1, "query reads the version");
                check(caps.S3TC, "query derives S3TC from the fake driver");
                check(caps.Anisotropy, "query derives anisotropy from the fake driver");
                check(caps.DrawElementsBaseVertex, "query reports the optional base-vertex entry point");
                check(caps.BorderClamp, "query reports border clamp from the fake driver");
                check(caps.CompressedFormats.size() == 3, "query reads the compressed format list");
                check(caps.RequiredEntryPointsPresent, "query marks the required table complete");
        }

        // Query: a missing required entry point is named, not silently ignored.
        {
                GlesApi api = {};
                api.GetIntegerv = fake_get_integer;
                api.GetString = fake_get_string;
                GlesCapabilities caps;
                std::string refusal;
                check(!Gles_Capabilities_Query(api, caps, refusal), "query fails without glGetStringi");
                check(refusal.find("glGetStringi") != std::string::npos,
                        "the missing entry point is named in the refusal");
        }

        // Requirement table: required/optional split is explicit.
        {
                GlesApi empty = {};
                check(strcmp(GlesApi_First_Missing(empty), "glGetIntegerv") == 0,
                        "an empty table names the first required entry point");
                check(!GlesApi_Has_Required(empty), "an empty table is not complete");

                GlesApi full = fake_api();
                check(GlesApi_First_Missing(full) == NULL, "a complete table has no missing required entry point");
                check(GlesApi_Has_Required(full), "a complete table reports complete");

                GlesApi optional_missing = fake_api();
                optional_missing.DrawElementsBaseVertex = NULL;
                optional_missing.TexParameterfv = NULL;
                check(GlesApi_First_Missing(optional_missing) == NULL,
                        "a missing optional entry point is not a missing required entry point");
        }

        // Report and line are readable and carry the important fields.
        {
                GlesCapabilities caps;
                Gles_Capabilities_Derive(capable_raw(), caps);
                caps.RequiredEntryPointsPresent = true;
                const std::string report = Gles_Capability_Report(caps);
                check(report.find("GLES device capabilities") != std::string::npos, "report has a title");
                check(report.find("GL_VENDOR: Test Vendor") != std::string::npos, "report has the vendor");
                check(report.find("depth24_stencil8=yes") != std::string::npos, "report has depth/stencil");
                check(report.find("s3tc=yes") != std::string::npos, "report has S3TC");
                check(report.find("anisotropy=yes") != std::string::npos, "report has anisotropy");
                check(report.find("border_clamp=yes") != std::string::npos, "report has border clamp");
                const std::string line = Gles_Capability_Line(caps);
                check(line.find("GLES 3.1") != std::string::npos, "line has the version");
                check(line.find("base_vertex=yes") != std::string::npos, "line has base vertex");
        }

        // Device policy: a failed capability query must not expose the base caps as if they were
        // device facts.  These are the values the old fabricated block returned.
        {
                GlesCapabilities caps = GlesCapabilities();
                GlesCapabilityPolicyResult policy;
                check(!Gles_Device_Capabilities_Usable(caps, false, policy),
                        "an invalid capability query is not usable");
                check(policy.MaxTextureExtent == 0,
                        "invalid capabilities advertise no texture limit");
                check(policy.MaxAnisotropy == 1 && !policy.AnisotropicFiltering,
                        "invalid capabilities advertise no anisotropy");
                const std::string refusal = Gles_Device_Capability_Refusal("glGetIntegerv failed");
                check(refusal.find("GLES device initialization refused") == 0,
                        "the refusal is named and stable");
                check(refusal.find("glGetIntegerv failed") != std::string::npos,
                        "the refusal carries the query failure");
        }

        // Device policy: valid limits are copied; anisotropy is advertised only when the query says
        // both the extension and a maximum above one are present.
        {
                GlesCapabilities caps = GlesCapabilities();
                caps.MaxTextureSize = 16384;
                caps.MaxRenderbufferSize = 16384;
                caps.MaxTextureImageUnits = 16;
                caps.Anisotropy = false;
                caps.MaxAnisotropy = 16;
                GlesCapabilityPolicyResult policy;
                check(Gles_Device_Capabilities_Usable(caps, true, policy),
                        "a complete capability block is usable");
                check(policy.MaxTextureExtent == 16384 && policy.MaxRenderbufferExtent == 16384,
                        "the queried texture and renderbuffer limits are copied");
                check(policy.MaxAnisotropy == 1 && !policy.AnisotropicFiltering,
                        "anisotropy 16 is not advertised without the anisotropy flag");
                check(policy.MaxTextureStages == 4 && policy.MaxSimultaneousTextures == 4,
                        "the stage limit is the fixed-function four");

                caps.Anisotropy = true;
                caps.MaxAnisotropy = 8;
                check(Gles_Device_Capabilities_Usable(caps, true, policy),
                        "a complete anisotropic capability block is usable");
                check(policy.AnisotropicFiltering && policy.MaxAnisotropy == 8,
                        "anisotropy is advertised only from the queried maximum");

                caps.Anisotropy = true;
                caps.MaxAnisotropy = 1;
                check(Gles_Device_Capabilities_Usable(caps, true, policy),
                        "anisotropy max 1 is still a usable device");
                check(policy.MaxAnisotropy == 1 && !policy.AnisotropicFiltering,
                        "anisotropy max 1 is not advertised as anisotropic");

                caps.MaxTextureImageUnits = 2;
                check(Gles_Device_Capabilities_Usable(caps, true, policy),
                        "a two-unit device is usable");
                check(policy.MaxTextureStages == 2 && policy.MaxSimultaneousTextures == 2,
                        "the stage limit cannot exceed the device's texture units");
        }

        // Device policy: an unknown mandatory limit is a refusal, not a fabricated value.
        {
                GlesCapabilities caps = GlesCapabilities();
                caps.MaxTextureSize = 0;
                caps.MaxRenderbufferSize = 16384;
                caps.MaxTextureImageUnits = 16;
                GlesCapabilityPolicyResult policy;
                check(!Gles_Device_Capabilities_Usable(caps, true, policy),
                        "an unknown texture limit refuses the device");
                check(policy.MaxTextureExtent == 0,
                        "an unknown texture limit advertises nothing");

                caps.MaxTextureSize = 16384;
                caps.MaxRenderbufferSize = 0;
                check(!Gles_Device_Capabilities_Usable(caps, true, policy),
                        "an unknown renderbuffer limit refuses the device");

                caps.MaxRenderbufferSize = 16384;
                caps.MaxTextureImageUnits = 0;
                check(!Gles_Device_Capabilities_Usable(caps, true, policy),
                        "an unknown texture-unit limit refuses the device");
        }

        printf("%s: %d checks, %d failures\n", failures == 0 ? "OK" : "FAILED", checks, failures);
        return failures == 0 ? 0 : 1;
}
