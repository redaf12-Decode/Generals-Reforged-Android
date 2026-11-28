// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GLSL ES programs for the GLES backend.  See GlesShaders.h.

#include "GlesShaders.h"

#include "Platform/D3D9Posix.h"
#include "ffvertex.h"
#include "ffshader.h"
#include "engineshader.h"
#include "sdl3shadercompile.h"

#include <SDL3/SDL.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

const char *const BACKEND_TAG = "gles-3.10";

// The varying locations, by semantic, exactly as sdl3target.h places them, so a fixed-function
// half and an engine half link against each other.
enum
{
        LOC_DIFFUSE = 0,
        LOC_SPECULAR = 1,
        LOC_TEX0 = 2,
        LOC_FOG = 10
};

void append(std::string &text, const char *format, ...)
{
        char line[1024];
        va_list args;
        va_start(args, format);
        vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        text += line;
}

bool has_bit(RenderUInt32 value, RenderUInt32 bit) { return (value & bit) != 0; }

// D3DCOLOR in memory is B, G, R, A; the vertex attribute reads it as UBYTE4_NORM, so the shader
// swaps the first and third components back.
const char *const DIFFUSE_SWIZZLE = ".zyxw";

unsigned coordinate_set_count(RenderUInt32 fvf)
{
        const unsigned sets = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        return sets;
}

// A material colour source, read as Build_Vertex_Description already simplified it.  The vertex
// locals are named apart from the output varyings so an unlit program that reads the material
// still compiles.
const char *material_source_expr(RenderUInt32 source, const char *material, bool has_vertex_diffuse, bool has_vertex_specular)
{
        if (source == D3DMCS_COLOR1 && has_vertex_diffuse) return "vertexDiffuse";
        if (source == D3DMCS_COLOR2 && has_vertex_specular) return "vertexSpecular";
        return material;
}

std::string colour_argument(RenderUInt32 raw, bool alpha)
{
        const RenderUInt32 base = raw & 0x0F;
        const bool complement = (raw & D3DTA_COMPLEMENT) != 0;
        const bool replicate = (raw & D3DTA_ALPHAREPLICATE) != 0;
        const char *name = "current";
        switch (base) {
        case D3DTA_DIFFUSE: name = "vDiffuse"; break;
        case D3DTA_CURRENT: name = "current"; break;
        case D3DTA_TEXTURE: name = "stageTex"; break;
        case D3DTA_TFACTOR: name = "TextureFactor"; break;
        case D3DTA_SPECULAR: name = "vSpecular"; break;
        case D3DTA_TEMP: name = "zhTemp"; break;
        default: name = "current"; break;
        }
        std::string expr = name;
        if (alpha) {
                expr = std::string("(") + expr + ").a";
        } else if (replicate) {
                expr = std::string("vec4((") + expr + ").a)";
        }
        if (complement) {
                expr = std::string("(") + (alpha ? "1.0 - " : "vec4(1.0) - ") + expr + ")";
        }
        return expr;
}

// The colour half of a texture-stage operation, on rgb.  Returns false for an operation the
// generator does not carry.
bool colour_operation(RenderUInt32 op, const std::string &c0, const std::string &c1, const std::string &c2,
        std::string &expr, std::string &refusal)
{
        switch (op) {
        case D3DTOP_SELECTARG1: expr = c1 + ".rgb"; return true;
        case D3DTOP_SELECTARG2: expr = c2 + ".rgb"; return true;
        case D3DTOP_MODULATE: expr = "(" + c1 + ".rgb * " + c2 + ".rgb)"; return true;
        case D3DTOP_MODULATE2X: expr = "(" + c1 + ".rgb * " + c2 + ".rgb * 2.0)"; return true;
        case D3DTOP_MODULATE4X: expr = "(" + c1 + ".rgb * " + c2 + ".rgb * 4.0)"; return true;
        case D3DTOP_ADD: expr = "(" + c1 + ".rgb + " + c2 + ".rgb)"; return true;
        case D3DTOP_ADDSIGNED: expr = "(" + c1 + ".rgb + " + c2 + ".rgb - 0.5)"; return true;
        case D3DTOP_ADDSIGNED2X: expr = "((" + c1 + ".rgb + " + c2 + ".rgb - 0.5) * 2.0)"; return true;
        case D3DTOP_SUBTRACT: expr = "(" + c1 + ".rgb - " + c2 + ".rgb)"; return true;
        case D3DTOP_ADDSMOOTH: expr = "(" + c1 + ".rgb + " + c2 + ".rgb - " + c1 + ".rgb * " + c2 + ".rgb)"; return true;
        case D3DTOP_BLENDDIFFUSEALPHA: expr = "mix(" + c2 + ".rgb, " + c1 + ".rgb, vDiffuse.a)"; return true;
        case D3DTOP_BLENDTEXTUREALPHA: expr = "mix(" + c2 + ".rgb, " + c1 + ".rgb, stageTex.a)"; return true;
        case D3DTOP_BLENDFACTORALPHA: expr = "mix(" + c2 + ".rgb, " + c1 + ".rgb, TextureFactor.a)"; return true;
        case D3DTOP_BLENDCURRENTALPHA: expr = "mix(" + c2 + ".rgb, " + c1 + ".rgb, previousAlpha)"; return true;
        case D3DTOP_DOTPRODUCT3: expr = "vec3(dot(" + c1 + ".rgb, " + c2 + ".rgb))"; return true;
        case D3DTOP_MULTIPLYADD: expr = "(" + c1 + ".rgb + " + c2 + ".rgb * " + c0 + ".rgb)"; return true;
        case D3DTOP_LERP: expr = "mix(" + c2 + ".rgb, " + c1 + ".rgb, " + c0 + ".rgb)"; return true;
        default:
                refusal = "a texture-stage colour operation the GLES generator does not carry";
                return false;
        }
}

bool alpha_operation(RenderUInt32 op, const std::string &a0, const std::string &a1, const std::string &a2,
        std::string &expr, std::string &refusal)
{
        switch (op) {
        case D3DTOP_SELECTARG1: expr = a1; return true;
        case D3DTOP_SELECTARG2: expr = a2; return true;
        case D3DTOP_MODULATE: expr = "(" + a1 + " * " + a2 + ")"; return true;
        case D3DTOP_MODULATE2X: expr = "(" + a1 + " * " + a2 + " * 2.0)"; return true;
        case D3DTOP_MODULATE4X: expr = "(" + a1 + " * " + a2 + " * 4.0)"; return true;
        case D3DTOP_ADD: expr = "(" + a1 + " + " + a2 + ")"; return true;
        case D3DTOP_ADDSIGNED: expr = "(" + a1 + " + " + a2 + " - 0.5)"; return true;
        case D3DTOP_ADDSIGNED2X: expr = "((" + a1 + " + " + a2 + " - 0.5) * 2.0)"; return true;
        case D3DTOP_SUBTRACT: expr = "(" + a1 + " - " + a2 + ")"; return true;
        case D3DTOP_ADDSMOOTH: expr = "(" + a1 + " + " + a2 + " - " + a1 + " * " + a2 + ")"; return true;
        case D3DTOP_BLENDDIFFUSEALPHA: expr = "mix(" + a2 + ", " + a1 + ", vDiffuse.a)"; return true;
        case D3DTOP_BLENDTEXTUREALPHA: expr = "mix(" + a2 + ", " + a1 + ", stageTex.a)"; return true;
        case D3DTOP_BLENDFACTORALPHA: expr = "mix(" + a2 + ", " + a1 + ", TextureFactor.a)"; return true;
        case D3DTOP_BLENDCURRENTALPHA: expr = "mix(" + a2 + ", " + a1 + ", previousAlpha)"; return true;
        default:
                refusal = "a texture-stage alpha operation the GLES generator does not carry";
                return false;
        }
}

const char *compare_operator(RenderUInt32 function)
{
        switch (function) {
        case D3DCMP_NEVER: return "false";
        case D3DCMP_LESS: return "(alphaValue < alphaReference)";
        case D3DCMP_EQUAL: return "(abs(alphaValue - alphaReference) < 1.0e-5)";
        case D3DCMP_LESSEQUAL: return "(alphaValue <= alphaReference)";
        case D3DCMP_GREATER: return "(alphaValue > alphaReference)";
        case D3DCMP_NOTEQUAL: return "(abs(alphaValue - alphaReference) >= 1.0e-5)";
        case D3DCMP_GREATEREQUAL: return "(alphaValue >= alphaReference)";
        case D3DCMP_ALWAYS: return "true";
        default: return "(alphaValue >= alphaReference)";
        }
}

const char *fog_expression(RenderUInt32 mode)
{
        switch (mode) {
        case D3DFOG_LINEAR: return "clamp((FogParameters.y - fogDepth) / max(FogParameters.y - FogParameters.x, 1.0e-6), 0.0, 1.0)";
        case D3DFOG_EXP: return "clamp(exp(-FogParameters.z * fogDepth), 0.0, 1.0)";
        case D3DFOG_EXP2: return "clamp(exp(-(FogParameters.z * fogDepth) * (FogParameters.z * fogDepth)), 0.0, 1.0)";
        default: return "1.0";
        }
}

} // namespace

//-------------------------------------------------------------------------------------------------
// The fixed-function vertex program.
//-------------------------------------------------------------------------------------------------

bool Gles_Fixed_Function_Vertex_GLSL(const VertexPipelineDescription &description, std::string &text, std::string &refusal)
{
        text.clear();
        const RenderUInt32 fvf = description.FVF;
        const bool pretransformed = (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW;
        const bool has_normal = has_bit(fvf, D3DFVF_NORMAL);
        const bool has_diffuse = has_bit(fvf, D3DFVF_DIFFUSE);
        const bool has_specular = has_bit(fvf, D3DFVF_SPECULAR);
        const unsigned sets = coordinate_set_count(fvf);
        const bool lighting = description.LightingEnabled && !pretransformed;

        if (!pretransformed && (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ) {
                refusal = "a blend-weighted position";
                return false;
        }

        append(text, "#version 310 es\n");
        append(text, "precision highp float;\n");
        append(text, "precision highp int;\n");
        append(text, "// %s fixed-function vertex program\n", BACKEND_TAG);

        append(text, "layout(std140) uniform VertexPipeline {\n");
        append(text, "    vec4 WorldViewProjection[4];\n");
        append(text, "    vec4 WorldView[4];\n");
        append(text, "    vec4 NormalTransform[4];\n");
        append(text, "    vec4 TextureMatrix[%u][4];\n", MAXIMUM_VERTEX_STAGES);
        append(text, "    vec4 MaterialAmbient;\n");
        append(text, "    vec4 MaterialDiffuse;\n");
        append(text, "    vec4 MaterialSpecular;\n");
        append(text, "    vec4 MaterialEmissive;\n");
        append(text, "    vec4 MaterialPower;\n");
        append(text, "    vec4 GlobalAmbient;\n");
        append(text, "    vec4 FogParameters;\n");
        append(text, "    vec4 ViewportInverse;\n");
        append(text, "    vec4 LightFields[%u][7];\n", MAXIMUM_VERTEX_LIGHTS);
        append(text, "};\n\n");

        // Inputs.
        append(text, "layout(location = 0) in %s aPosition;\n", pretransformed ? "vec4" : "vec3");
        if (has_normal && !pretransformed) append(text, "layout(location = 1) in vec3 aNormal;\n");
        if (has_diffuse) append(text, "layout(location = 2) in vec4 aDiffuse;\n");
        if (has_specular) append(text, "layout(location = 3) in vec4 aSpecular;\n");
        for (unsigned set = 0; set < sets && set < MAXIMUM_VERTEX_STAGES; ++set) {
                append(text, "layout(location = %u) in vec2 aTexCoord%u;\n", 4 + set, set);
        }

        // Outputs, at the locations sdl3target.h gives each semantic.
        append(text, "layout(location = %u) out vec4 vDiffuse;\n", LOC_DIFFUSE);
        append(text, "layout(location = %u) out vec4 vSpecular;\n", LOC_SPECULAR);
        for (unsigned stage = 0; stage < MAXIMUM_VERTEX_STAGES; ++stage) {
                append(text, "layout(location = %u) out vec2 vTexCoord%u;\n", LOC_TEX0 + stage, stage);
        }
        append(text, "layout(location = %u) out float vFog;\n\n", LOC_FOG);

        append(text, "vec4 mul_rows(vec4 rows[4], vec4 v) {\n");
        append(text, "    return vec4(dot(rows[0], v), dot(rows[1], v), dot(rows[2], v), dot(rows[3], v));\n");
        append(text, "}\n\n");

        append(text, "void main()\n{\n");
        append(text, "    vec4 position = %s;\n", pretransformed ? "aPosition" : "vec4(aPosition, 1.0)");
        append(text, "    vec4 viewPosition = mul_rows(WorldView, position);\n");
        if (pretransformed) {
                append(text, "    float reciprocalW = (position.w == 0.0) ? 1.0 : position.w;\n");
                append(text, "    float w = 1.0 / reciprocalW;\n");
                append(text, "    vec2 normalised = position.xy * ViewportInverse.xy;\n");
                append(text, "    gl_Position = vec4((normalised.x * 2.0 - 1.0) * w, (1.0 - normalised.y * 2.0) * w, position.z * w, w);\n");
        } else {
                append(text, "    gl_Position = mul_rows(WorldViewProjection, position);\n");
        }

        // Vertex colours.
        if (has_diffuse) {
                append(text, "    vec4 vertexDiffuse = aDiffuse%s;\n", DIFFUSE_SWIZZLE);
        } else {
                append(text, "    vec4 vertexDiffuse = vec4(1.0);\n");
        }
        if (has_specular) {
                append(text, "    vec4 vertexSpecular = aSpecular%s;\n", DIFFUSE_SWIZZLE);
        } else {
                append(text, "    vec4 vertexSpecular = vec4(0.0);\n");
        }

        // The material sources the description carries (already simplified by Build_Vertex_Description).
        const bool useVertexColour = description.ColourVertexEnabled;
        const char *diffuseSource = useVertexColour
                ? material_source_expr(description.DiffuseMaterialSource, "MaterialDiffuse", has_diffuse, has_specular)
                : "MaterialDiffuse";
        const char *ambientSource = useVertexColour
                ? material_source_expr(description.AmbientMaterialSource, "MaterialAmbient", has_diffuse, has_specular)
                : "MaterialAmbient";
        const char *emissiveSource = useVertexColour
                ? material_source_expr(description.EmissiveMaterialSource, "MaterialEmissive", has_diffuse, has_specular)
                : "MaterialEmissive";
        const char *specularSource = useVertexColour
                ? material_source_expr(description.SpecularMaterialSource, "MaterialSpecular", has_diffuse, has_specular)
                : "MaterialSpecular";

        if (lighting) {
                append(text, "    vec3 normal = vec3(0.0, 0.0, 1.0);\n");
                if (has_normal) {
                        append(text, "    normal = normalize(vec3(dot(NormalTransform[0], vec4(aNormal, 0.0)),\n");
                        append(text, "        dot(NormalTransform[1], vec4(aNormal, 0.0)), dot(NormalTransform[2], vec4(aNormal, 0.0))));\n");
                }
                append(text, "    vec3 eye = %s;\n", description.LocalViewer ? "normalize(-viewPosition.xyz)" : "vec3(0.0, 0.0, 1.0)");
                append(text, "    vec3 ambientAccum = vec3(0.0);\n");
                append(text, "    vec3 diffuseAccum = vec3(0.0);\n");
                append(text, "    vec3 specularAccum = vec3(0.0);\n");
                for (unsigned light = 0; light < description.LightCount && light < MAXIMUM_VERTEX_LIGHTS; ++light) {
                        const RenderUInt32 type = description.Lights[light].Type;
                        append(text, "    {\n");
                        append(text, "        vec4 lightPosition = LightFields[%u][0];\n", light);
                        append(text, "        vec4 lightDirection = LightFields[%u][1];\n", light);
                        append(text, "        vec4 lightDiffuse = LightFields[%u][2];\n", light);
                        append(text, "        vec4 lightSpecular = LightFields[%u][3];\n", light);
                        append(text, "        vec4 lightAttenuation = LightFields[%u][4];\n", light);
                        append(text, "        vec4 lightSpot = LightFields[%u][5];\n", light);
                        append(text, "        vec4 lightAmbient = LightFields[%u][6];\n", light);
                        append(text, "        vec3 lightVector;\n");
                        append(text, "        float attenuation = 1.0;\n");
                        if (type == D3DLIGHT_DIRECTIONAL) {
                                append(text, "        lightVector = normalize(-lightDirection.xyz);\n");
                        } else {
                                append(text, "        vec3 toLight = lightPosition.xyz - viewPosition.xyz;\n");
                                append(text, "        float distance = length(toLight);\n");
                                append(text, "        lightVector = distance > 0.0 ? toLight / distance : vec3(0.0, 0.0, 1.0);\n");
                                append(text, "        attenuation = 1.0 / max(lightAttenuation.x + lightAttenuation.y * distance + lightAttenuation.z * distance * distance, 1.0e-6);\n");
                                append(text, "        if (lightAttenuation.w > 0.0 && distance > lightAttenuation.w) attenuation = 0.0;\n");
                                if (type == D3DLIGHT_SPOT) {
                                        append(text, "        float cosAngle = dot(-lightVector, normalize(lightDirection.xyz));\n");
                                        append(text, "        float spotFactor = clamp((cosAngle - lightSpot.x) / max(lightSpot.y - lightSpot.x, 1.0e-6), 0.0, 1.0);\n");
                                        append(text, "        attenuation *= pow(spotFactor, max(lightSpot.z, 1.0));\n");
                                }
                        }
                        append(text, "        float nDotL = max(dot(normal, lightVector), 0.0);\n");
                        append(text, "        ambientAccum += lightAmbient.rgb * attenuation;\n");
                        append(text, "        diffuseAccum += lightDiffuse.rgb * nDotL * attenuation;\n");
                        append(text, "        if (nDotL > 0.0) {\n");
                        append(text, "            vec3 halfway = normalize(lightVector + eye);\n");
                        append(text, "            specularAccum += lightSpecular.rgb * pow(max(dot(normal, halfway), 0.0), max(MaterialPower.x, 1.0)) * attenuation;\n");
                        append(text, "        }\n");
                        append(text, "    }\n");
                }
                append(text, "    vec3 litAmbient = (%s).rgb * (GlobalAmbient.rgb + ambientAccum);\n", ambientSource);
                append(text, "    vec3 litDiffuse = (%s).rgb * diffuseAccum;\n", diffuseSource);
                if (description.SpecularEnabled) {
                        append(text, "    vec3 litSpecular = (%s).rgb * specularAccum;\n", specularSource);
                } else {
                        append(text, "    vec3 litSpecular = vec3(0.0);\n");
                }
                append(text, "    vec3 emissive = (%s).rgb;\n", emissiveSource);
                append(text, "    vDiffuse = vec4(emissive + litAmbient + litDiffuse, (%s).a);\n", diffuseSource);
                append(text, "    vSpecular = vec4(litSpecular, (%s).a);\n", specularSource);
        } else {
                if (useVertexColour && has_diffuse) {
                        append(text, "    vDiffuse = vertexDiffuse;\n");
                } else {
                        append(text, "    vDiffuse = MaterialDiffuse;\n");
                }
                if (description.SpecularEnabled) {
                        append(text, "    vSpecular = %s;\n", useVertexColour && has_specular ? "vertexSpecular" : "MaterialSpecular");
                } else {
                        append(text, "    vSpecular = vec4(0.0);\n");
                }
        }

        // Texture coordinates, one output per stage, generated from the stage's coordinate set.
        for (unsigned stage = 0; stage < MAXIMUM_VERTEX_STAGES; ++stage) {
                const bool used = stage < description.StageCount;
                const RenderUInt32 coordinateIndex = used ? description.Stages[stage].TextureCoordinateIndex : 0;
                const unsigned generation = coordinateIndex & 0xFFFF0000u;
                const unsigned set = coordinateIndex & 0xFFFFu;
                if (used && generation != D3DTSS_TCI_PASSTHRU) {
                        refusal = "a generated texture coordinate (only passthrough is carried)";
                        return false;
                }
                if (!used || set >= sets) {
                        append(text, "    vTexCoord%u = vec2(0.0);\n", stage);
                        continue;
                }
                const RenderUInt32 transform = description.Stages[stage].TextureTransformFlags;
                if (transform & D3DTTFF_PROJECTED) {
                        refusal = "a projected texture transform";
                        return false;
                }
                if ((transform & 0x0F) == D3DTTFF_DISABLE) {
                        append(text, "    vTexCoord%u = aTexCoord%u;\n", stage, set);
                } else {
                        append(text, "    vTexCoord%u = mul_rows(TextureMatrix[%u], vec4(aTexCoord%u, 0.0, 1.0)).xy;\n", stage, stage, set);
                }
        }

        // Fog.
        if (description.FogEnabled) {
                append(text, "    float fogDepth = %s;\n", pretransformed ? "1.0 / max(1.0 / max(position.w, 1.0e-6), 1.0e-6)" : "-viewPosition.z");
                append(text, "    vFog = %s;\n", fog_expression(description.FogVertexMode));
        } else {
                append(text, "    vFog = 1.0;\n");
        }
        append(text, "}\n");
        return true;
}

//-------------------------------------------------------------------------------------------------
// The fixed-function pixel program.
//-------------------------------------------------------------------------------------------------

bool Gles_Fixed_Function_Pixel_GLSL(const CombinerDescription &description, std::string &text, std::string &refusal)
{
        text.clear();
        append(text, "#version 310 es\n");
        append(text, "precision highp float;\n");
        append(text, "precision highp int;\n");
        append(text, "precision highp sampler2D;\n");
        append(text, "// %s fixed-function pixel program\n", BACKEND_TAG);

        append(text, "layout(std140) uniform CombinerConstants {\n");
        append(text, "    vec4 TextureFactor;\n");
        append(text, "    vec4 FogColour;\n");
        append(text, "    vec4 AlphaReference;\n");
        append(text, "};\n\n");

        append(text, "layout(location = %u) in vec4 vDiffuse;\n", LOC_DIFFUSE);
        append(text, "layout(location = %u) in vec4 vSpecular;\n", LOC_SPECULAR);
        for (unsigned stage = 0; stage < MAXIMUM_COMBINER_STAGES; ++stage) {
                append(text, "layout(location = %u) in vec2 vTexCoord%u;\n", LOC_TEX0 + stage, stage);
        }
        append(text, "layout(location = %u) in float vFog;\n\n", LOC_FOG);

        for (unsigned stage = 0; stage < description.StageCount && stage < MAXIMUM_COMBINER_STAGES; ++stage) {
                if (description.Stages[stage].TextureBound) {
                        append(text, "uniform sampler2D Texture%u;\n", stage);
                }
        }
        append(text, "\nlayout(location = 0) out vec4 outColor;\n\n");

        append(text, "void main()\n{\n");
        append(text, "    vec4 current = vDiffuse;\n");
        append(text, "    vec4 zhTemp = vec4(0.0);\n");

        for (unsigned stage = 0; stage < description.StageCount && stage < MAXIMUM_COMBINER_STAGES; ++stage) {
                const CombinerStage &s = description.Stages[stage];
                append(text, "    {\n");
                if (s.TextureBound) {
                        append(text, "        vec4 stageTex = texture(Texture%u, vTexCoord%u);\n", stage, stage);
                } else {
                        append(text, "        vec4 stageTex = vec4(1.0);\n");
                }
                const std::string c0 = colour_argument(s.ColourArgument0, false);
                const std::string c1 = colour_argument(s.ColourArgument1, false);
                const std::string c2 = colour_argument(s.ColourArgument2, false);
                const std::string a0 = colour_argument(s.AlphaArgument0, true);
                const std::string a1 = colour_argument(s.AlphaArgument1, true);
                const std::string a2 = colour_argument(s.AlphaArgument2, true);
                append(text, "        vec4 stageC0 = %s;\n", c0.c_str());
                append(text, "        vec4 stageC1 = %s;\n", c1.c_str());
                append(text, "        vec4 stageC2 = %s;\n", c2.c_str());
                append(text, "        float stageA0 = %s;\n", a0.c_str());
                append(text, "        float stageA1 = %s;\n", a1.c_str());
                append(text, "        float stageA2 = %s;\n", a2.c_str());
                append(text, "        float previousAlpha = current.a;\n");
                std::string colourExpr, alphaExpr;
                if (!colour_operation(s.ColourOperation, "stageC0", "stageC1", "stageC2", colourExpr, refusal)) {
                        return false;
                }
                if (!alpha_operation(s.AlphaOperation, "stageA0", "stageA1", "stageA2", alphaExpr, refusal)) {
                        return false;
                }
                append(text, "        current.rgb = %s;\n", colourExpr.c_str());
                append(text, "        current.a = %s;\n", alphaExpr.c_str());
                append(text, "    }\n");
        }

        if (description.SpecularAdd) {
                append(text, "    current.rgb += vSpecular.rgb;\n");
        }
        if (description.PixelPipeline.AlphaTestEnabled) {
                append(text, "    float alphaValue = clamp(current.a, 0.0, 1.0) * 255.0;\n");
                append(text, "    float alphaReference = AlphaReference.x;\n");
                append(text, "    if (!(%s)) discard;\n", compare_operator(description.PixelPipeline.AlphaFunction));
        }
        if (description.PixelPipeline.FogEnabled) {
                append(text, "    current.rgb = mix(FogColour.rgb, current.rgb, vFog);\n");
        }
        append(text, "    outColor = current;\n");
        append(text, "}\n");
        return true;
}

//-------------------------------------------------------------------------------------------------
// The program cache.
//-------------------------------------------------------------------------------------------------

namespace {

bool translate_hlsl(const std::string &hlsl, bool vertex, std::string &glsl, std::string &log)
{
        std::vector<unsigned char> spirv;
        if (!SDL3_Compile_HLSL_To_SPIRV(hlsl, vertex, spirv, log)) {
                return false;
        }
        return SDL3_Translate_SPIRV_To_GLSL_ES(spirv, vertex, glsl, log);
}

// The texture stage a sampler uniform belongs to: the last run of digits in its name.  Fixed
// programs name it Texture0..3; SPIRV-Cross combines an engine program's image and sampler as
// SPIRV_Cross_Combined<Image><Sampler>, both carrying the stage the generator registered them at.
int sampler_stage(const char *name)
{
        int last = -1;
        bool have = false;
        for (const char *p = name; *p != '\0'; ++p) {
                if (*p >= '0' && *p <= '9') {
                        if (!have) { last = 0; have = true; }
                        last = last * 10 + (*p - '0');
                } else {
                        have = false;
                }
        }
        return (last >= 0 && last < (int)GlesProgram::MAXIMUM_SAMPLERS) ? last : -1;
}

} // namespace

struct GlesShaders::Memo
{
        enum { SLOTS = 4 };
        struct Entry
        {
                bool Used;
                int VertexEngine;
                int PixelEngine;
                VertexPipelineDescription Vertex;
                CombinerDescription Combiner;
                const GlesProgram *Result;
        } Slots[SLOTS];
        unsigned Next;

        Memo() : Next(0)
        {
                memset(Slots, 0, sizeof(Slots));
        }

        void Clear()
        {
                memset(Slots, 0, sizeof(Slots));
                Next = 0;
        }

        /// The same description pair, byte for byte.  Every description is built with a memset first,
        /// so its padding is part of what it means and memcmp is exact.
        const GlesProgram *Find(int vertexEngine, const VertexPipelineDescription &vertex, int pixelEngine,
                const CombinerDescription &combiner) const
        {
                for (unsigned slot = 0; slot < SLOTS; ++slot) {
                        const Entry &entry = Slots[slot];
                        if (entry.Used && entry.VertexEngine == vertexEngine && entry.PixelEngine == pixelEngine
                                && memcmp(&entry.Vertex, &vertex, sizeof(vertex)) == 0
                                && memcmp(&entry.Combiner, &combiner, sizeof(combiner)) == 0) {
                                return entry.Result;
                        }
                }
                return NULL;
        }

        void Remember(int vertexEngine, const VertexPipelineDescription &vertex, int pixelEngine,
                const CombinerDescription &combiner, const GlesProgram *result)
        {
                Entry &entry = Slots[Next];
                Next = (Next + 1) % SLOTS;
                entry.Used = true;
                entry.VertexEngine = vertexEngine;
                entry.PixelEngine = pixelEngine;
                entry.Vertex = vertex;
                entry.Combiner = combiner;
                entry.Result = result;
        }
};

GlesShaders::GlesShaders(GlesApi &api) :
        Quick(new Memo()),
        QuickHits(0),
        QuickMisses(0),
        Api(api),
        Built(0),
        Refused(0),
        CompileMs(0.0)
{
}

GlesShaders::~GlesShaders()
{
        Release_All();
        delete Quick;
        Quick = NULL;
}

void GlesShaders::Release_All()
{
        for (std::map<std::string, GlesProgram>::iterator it = Programs.begin(); it != Programs.end(); ++it) {
                if (it->second.Program != 0 && Api.DeleteProgram != NULL) {
                        Api.DeleteProgram(it->second.Program);
                }
        }
        Programs.clear();
        // The memo holds pointers into the map, so it cannot outlive its contents.
        if (Quick != NULL) Quick->Clear();
}

const GlesProgram &GlesShaders::Program(int vertexEngine, const VertexPipelineDescription &vertex,
        int pixelEngine, const CombinerDescription &combiner)
{
        const bool engineVertex = vertexEngine >= 0;
        const bool enginePixel = pixelEngine >= 0;

        const GlesProgram *memoized = Quick->Find(vertexEngine, vertex, pixelEngine, combiner);
        if (memoized != NULL) {
                ++QuickHits;
                return *memoized;
        }
        ++QuickMisses;

        std::string vertexKey;
        if (engineVertex) {
                vertexKey = std::string("engine:") + EngineShader_Name((EngineShaderProgram)vertexEngine);
        } else {
                vertexKey = VertexShader_Key(vertex);
        }
        std::string pixelKey;
        if (enginePixel) {
                pixelKey = std::string("engine:") + EngineShader_Name((EngineShaderProgram)pixelEngine);
                // The pipeline flags are written into an engine pixel program, so they are part of it.
                pixelKey += CombinerShader_Pipeline_Key(combiner.PixelPipeline);
        } else {
                pixelKey = CombinerShader_Key(combiner);
        }
        const std::string key = std::string(BACKEND_TAG) + ":v:" + vertexKey + "|p:" + pixelKey;

        std::map<std::string, GlesProgram>::iterator existing = Programs.find(key);
        if (existing != Programs.end()) {
                Quick->Remember(vertexEngine, vertex, pixelEngine, combiner, &existing->second);
                return existing->second;
        }

        std::string vertexText, pixelText, refusal;
        bool ok = true;
        if (engineVertex) {
                std::string hlsl;
                if (!EngineShader_Vertex_Program((EngineShaderProgram)vertexEngine, hlsl, VERTEX_SHADER_TARGET_SDL3_GPU)) {
                        refusal = std::string("no GLES transcription for the engine vertex program ")
                                + EngineShader_Name((EngineShaderProgram)vertexEngine);
                        ok = false;
                } else if (!translate_hlsl(hlsl, true, vertexText, refusal)) {
                        refusal = "engine vertex program: " + refusal;
                        ok = false;
                }
        } else if (!Gles_Fixed_Function_Vertex_GLSL(vertex, vertexText, refusal)) {
                ok = false;
        }
        if (ok) {
                if (enginePixel) {
                        std::string hlsl;
                        if (!EngineShader_Pixel_Program((EngineShaderProgram)pixelEngine, combiner.PixelPipeline, hlsl,
                                COMBINER_SHADER_TARGET_SDL3_GPU)) {
                                refusal = std::string("no GLES transcription for the engine pixel program ")
                                        + EngineShader_Name((EngineShaderProgram)pixelEngine);
                                ok = false;
                        } else if (!translate_hlsl(hlsl, false, pixelText, refusal)) {
                                refusal = "engine pixel program: " + refusal;
                                ok = false;
                        }
                } else if (!Gles_Fixed_Function_Pixel_GLSL(combiner, pixelText, refusal)) {
                        ok = false;
                }
        }

        if (!ok) {
                GlesProgram refused;
                refused.Key = key;
                refused.Refusal = refusal;
                ++Refused;
                fprintf(stderr, "GlesShaders: program %s refused: %s\n", key.c_str(), refusal.c_str());
                GlesProgram &stored = Programs[key] = refused;
                Quick->Remember(vertexEngine, vertex, pixelEngine, combiner, &stored);
                return stored;
        }
        GlesProgram &made = Make(key, vertexText, pixelText, engineVertex, enginePixel);
        Quick->Remember(vertexEngine, vertex, pixelEngine, combiner, &made);
        return made;
}

bool GlesShaders::Compile_Stage(GLuint program, GLenum stage, const std::string &text, std::string &log)
{
        GLuint shader = Api.CreateShader(stage);
        if (shader == 0) {
                log = "glCreateShader failed";
                return false;
        }
        const GLchar *source = text.c_str();
        Api.ShaderSource(shader, 1, &source, NULL);
        Api.CompileShader(shader);
        GLint compiled = 0;
        Api.GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (!compiled) {
                GLint length = 0;
                Api.GetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
                std::string info(length > 1 ? (size_t)length : 1, '\0');
                GLsizei written = 0;
                Api.GetShaderInfoLog(shader, length, &written, &info[0]);
                info.resize(written > 0 ? (size_t)written : 0);
                log = (stage == GL_VERTEX_SHADER ? "vertex: " : "pixel: ") + info;
                Api.DeleteShader(shader);
                return false;
        }
        Api.AttachShader(program, shader);
        Api.DeleteShader(shader);       // the program keeps it alive until it is deleted
        return true;
}

GlesProgram &GlesShaders::Make(const std::string &key, const std::string &vertex_text, const std::string &pixel_text,
        bool engine_vertex, bool engine_pixel)
{
        GlesProgram &program = Programs[key];
        program.Key = key;
        program.Program = 0;
        const Uint64 start = SDL_GetTicksNS();
        GLuint linked = Api.CreateProgram();
        std::string log;
        bool ok = linked != 0;
        if (ok) ok = Compile_Stage(linked, GL_VERTEX_SHADER, vertex_text, log);
        if (ok) ok = Compile_Stage(linked, GL_FRAGMENT_SHADER, pixel_text, log);
        if (ok) {
                Api.LinkProgram(linked);
                GLint status = 0;
                Api.GetProgramiv(linked, GL_LINK_STATUS, &status);
                if (!status) {
                        GLint length = 0;
                        Api.GetProgramiv(linked, GL_INFO_LOG_LENGTH, &length);
                        std::string info(length > 1 ? (size_t)length : 1, '\0');
                        GLsizei written = 0;
                        Api.GetProgramInfoLog(linked, length, &written, &info[0]);
                        info.resize(written > 0 ? (size_t)written : 0);
                        log = "link: " + info;
                        ok = false;
                }
        }
        CompileMs += (double)(SDL_GetTicksNS() - start) / 1.0e6;
        if (!ok) {
                if (linked != 0) Api.DeleteProgram(linked);
                program.Refusal = log.empty() ? "the driver refused the program" : log;
                ++Refused;
                Dump(key, vertex_text, pixel_text);
                fprintf(stderr, "GlesShaders: program %s refused: %s\n", key.c_str(), program.Refusal.c_str());
                return program;
        }
        program.Program = linked;
        Introspect(program, engine_vertex, engine_pixel);
        ++Built;
        return program;
}

void GlesShaders::Introspect(GlesProgram &program, bool engine_vertex, bool engine_pixel)
{
        const char *vertexBlock = engine_vertex ? "EngineConstants" : "VertexPipeline";
        const char *pixelBlock = engine_pixel ? "EngineConstants" : "CombinerConstants";

        GLuint block = Api.GetUniformBlockIndex(program.Program, vertexBlock);
        if (block != GL_INVALID_INDEX) {
                GLint size = 0;
                Api.GetActiveUniformBlockiv(program.Program, block, GL_UNIFORM_BLOCK_DATA_SIZE, &size);
                program.VertexBlock = (int)block;
                program.VertexBlockBytes = size > 0 ? (unsigned)size : 0;
                Api.UniformBlockBinding(program.Program, block, 0);
        }
        block = Api.GetUniformBlockIndex(program.Program, pixelBlock);
        if (block != GL_INVALID_INDEX) {
                GLint size = 0;
                Api.GetActiveUniformBlockiv(program.Program, block, GL_UNIFORM_BLOCK_DATA_SIZE, &size);
                program.PixelBlock = (int)block;
                program.PixelBlockBytes = size > 0 ? (unsigned)size : 0;
                Api.UniformBlockBinding(program.Program, block, 1);
        }

        for (unsigned stage = 0; stage < GlesProgram::MAXIMUM_SAMPLERS; ++stage) {
                char name[16];
                snprintf(name, sizeof(name), "Texture%u", stage);
                GLint location = Api.GetUniformLocation(program.Program, name);
                if (location >= 0) {
                        program.SamplerLocation[stage] = location;
                }
        }
        // An engine program's samplers are combined and renamed by SPIRV-Cross; find them by the
        // stage their name ends at.
        GLint active = 0;
        Api.GetProgramiv(program.Program, GL_ACTIVE_UNIFORMS, &active);
        for (GLint i = 0; i < active; ++i) {
                char name[128] = { 0 };
                GLsizei length = 0;
                GLint size = 0;
                GLenum type = 0;
                Api.GetActiveUniform(program.Program, (GLuint)i, sizeof(name) - 1, &length, &size, &type, name);
                if (type != GL_SAMPLER_2D) {
                        continue;
                }
                const int stage = sampler_stage(name);
                if (stage >= 0 && program.SamplerLocation[stage] < 0) {
                        program.SamplerLocation[stage] = Api.GetUniformLocation(program.Program, name);
                }
        }
}

void GlesShaders::Dump(const std::string &key, const std::string &vertex_text, const std::string &pixel_text)
{
        const char *folder = getenv("ZH_GLES_DUMP_PROGRAMS");
        if (folder == NULL || folder[0] == '\0') {
                return;
        }
        static unsigned dumped = 0;
        const unsigned index = ++dumped;
        char path[1024];
        snprintf(path, sizeof(path), "%s/%u-v.glsl", folder, index);
        if (FILE *file = fopen(path, "wb")) {
                fwrite(vertex_text.data(), 1, vertex_text.size(), file);
                fclose(file);
        }
        snprintf(path, sizeof(path), "%s/%u-p.glsl", folder, index);
        if (FILE *file = fopen(path, "wb")) {
                fwrite(pixel_text.data(), 1, pixel_text.size(), file);
                fclose(file);
        }
        snprintf(path, sizeof(path), "%s/programs.txt", folder);
        if (FILE *file = fopen(path, "ab")) {
                fprintf(file, "%u %s\n", index, key.c_str());
                fclose(file);
        }
}

//-------------------------------------------------------------------------------------------------
// The vertex layout the generated programs declare.
//-------------------------------------------------------------------------------------------------

bool GlesShaders::Vertex_Layout(RenderUInt32 fvf, Layout &layout, std::string &refusal)
{
        memset(&layout, 0, sizeof(layout));
        unsigned offset = 0;
        const RenderUInt32 position = fvf & D3DFVF_POSITION_MASK;
        const auto add = [&layout](GLuint location, GLint components, GLenum type, GLboolean normalised, unsigned at) {
                if (layout.Count >= Layout::MAXIMUM) return;
                Attribute &attribute = layout.Attributes[layout.Count++];
                attribute.Location = location;
                attribute.Components = components;
                attribute.Type = type;
                attribute.Normalised = normalised;
                attribute.Offset = at;
        };
        if (position == D3DFVF_XYZ) {
                add(0, 3, GL_FLOAT, GL_FALSE, offset);
                offset += 12;
        } else if (position == D3DFVF_XYZRHW) {
                add(0, 4, GL_FLOAT, GL_FALSE, offset);
                offset += 16;
        } else {
                refusal = "a blend-weighted position (vertex blending)";
                return false;
        }
        if (fvf & D3DFVF_NORMAL) {
                add(1, 3, GL_FLOAT, GL_FALSE, offset);
                offset += 12;
        }
        if (fvf & D3DFVF_PSIZE) {
                offset += 4;
        }
        if (fvf & D3DFVF_DIFFUSE) {
                add(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, offset);
                offset += 4;
        }
        if (fvf & D3DFVF_SPECULAR) {
                add(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, offset);
                offset += 4;
        }
        const unsigned sets = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        for (unsigned set = 0; set < sets; ++set) {
                static const unsigned COUNT_OF_BITS[4] = { 2, 3, 4, 1 };
                const unsigned floats = COUNT_OF_BITS[(fvf >> (16 + set * 2)) & 3];
                if (set < 4) {
                        // The generated programs declare every coordinate set as two floats.
                        add(4 + set, 2, GL_FLOAT, GL_FALSE, offset);
                }
                offset += floats * 4;
        }
        layout.Stride = offset;
        return true;
}
