// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GLSL ES text of the fixed-function programs.  See GlesProgramText.h.
//
// This file is deliberately free of GL: the two generators are string builders over the descriptions
// the engine's own VertexShader_Generate/CombinerShader_Generate fill in, which is what lets the host
// tests generate every program this backend can emit and put the text through a GLSL ES 3.10 front end
// without a device.

#include "GlesProgramText.h"

#include "GlesTexCoord.h"
#include "Platform/D3D9Posix.h"
#include "ffvertex.h"
#include "ffshader.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

const char *const BACKEND_TAG = "gles-3.10";

namespace {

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

// A material colour source, read as Build_Vertex_Description already simplified it.  The vertex
// locals are named apart from the output varyings so an unlit program that reads the material
// still compiles.
const char *material_source_expr(RenderUInt32 source, const char *material, bool has_vertex_diffuse, bool has_vertex_specular)
{
        if (source == D3DMCS_COLOR1 && has_vertex_diffuse) return "vertexDiffuse";
        if (source == D3DMCS_COLOR2 && has_vertex_specular) return "vertexSpecular";
        return material;
}

bool texture_argument_valid(RenderUInt32 raw)
{
        return (raw & D3DTA_SELECTMASK) <= D3DTA_CONSTANT;
}

std::string colour_argument(RenderUInt32 raw, bool alpha, const std::string &constant)
{
        const RenderUInt32 base = raw & D3DTA_SELECTMASK;
        const bool complement = (raw & D3DTA_COMPLEMENT) != 0;
        const bool replicate = (raw & D3DTA_ALPHAREPLICATE) != 0;
        std::string name = "current";
        switch (base) {
        case D3DTA_DIFFUSE: name = "vDiffuse"; break;
        case D3DTA_CURRENT: name = "current"; break;
        case D3DTA_TEXTURE: name = "stageTex"; break;
        case D3DTA_TFACTOR: name = "TextureFactor"; break;
        case D3DTA_SPECULAR: name = "vSpecular"; break;
        case D3DTA_TEMP: name = "zhTemp"; break;
        case D3DTA_CONSTANT: name = constant; break;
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

// The signed dot product D3D9's D3DTOP_DOTPRODUCT3 performs, saturated to [0,1].  D3D9 remaps both
// operands from [0,1] to [-1,1], takes the dot, and replicates the saturated result to every channel.
std::string dot3_expression(const std::string &a, const std::string &b)
{
        return "clamp(dot((" + a + ").rgb * 2.0 - 1.0, (" + b + ").rgb * 2.0 - 1.0), 0.0, 1.0)";
}

// The colour half of a texture-stage operation, on rgb.  Returns false for an operation the
// generator does not carry.
bool colour_operation(RenderUInt32 op, const std::string &c0, const std::string &c1, const std::string &c2,
        std::string &expr, std::string &refusal)
{
        switch (op) {
        case D3DTOP_DISABLE: expr = "current.rgb"; return true;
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
        case D3DTOP_BLENDTEXTUREALPHAPM:
                expr = "(" + c1 + ".rgb + " + c2 + ".rgb * (1.0 - stageTex.a))"; return true;
        case D3DTOP_MODULATEALPHA_ADDCOLOR:
                expr = "(" + c1 + ".rgb + " + c1 + ".a * " + c2 + ".rgb)"; return true;
        case D3DTOP_MODULATECOLOR_ADDALPHA:
                expr = "(" + c1 + ".rgb * " + c2 + ".rgb + " + c1 + ".a)"; return true;
        case D3DTOP_MODULATEINVALPHA_ADDCOLOR:
                expr = "((1.0 - " + c1 + ".a) * " + c2 + ".rgb + " + c1 + ".rgb)"; return true;
        case D3DTOP_MODULATEINVCOLOR_ADDALPHA:
                expr = "((vec3(1.0) - " + c1 + ".rgb) * " + c2 + ".rgb + " + c1 + ".a)"; return true;
        case D3DTOP_DOTPRODUCT3: expr = "vec3(" + dot3_expression(c1, c2) + ")"; return true;
        case D3DTOP_MULTIPLYADD: expr = "(" + c0 + ".rgb + " + c1 + ".rgb * " + c2 + ".rgb)"; return true;
        case D3DTOP_LERP: expr = "mix(" + c2 + ".rgb, " + c1 + ".rgb, " + c0 + ".rgb)"; return true;
        default:
                refusal = "a texture-stage colour operation the GLES generator does not carry";
                return false;
        }
}

// The alpha operations read the second and third arguments only: D3D9's alpha blend takes its operand
// from ALPHAARG1 and ALPHAARG2, and no operation names ALPHAARG0.  For the four modulate-and-add
// operations D3D9 leaves the alpha result undefined and the engine does not read it; keep ARG1 there
// rather than inventing a colour-channel value.  DOTPRODUCT3 is handled by the caller, which has the
// colour operands it needs.
bool alpha_operation(RenderUInt32 op, const std::string &a0, const std::string &a1, const std::string &a2,
        std::string &expr, std::string &refusal)
{
        switch (op) {
        case D3DTOP_DISABLE: expr = "current.a"; return true;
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
        case D3DTOP_MULTIPLYADD: expr = "(" + a0 + " + " + a1 + " * " + a2 + ")"; return true;
        case D3DTOP_LERP: expr = "mix(" + a2 + ", " + a1 + ", " + a0 + ")"; return true;
        case D3DTOP_DOTPRODUCT3:
                // DOTPRODUCT3 is a colour operation: its signed dot needs the RGB arguments, and
                // D3D9 does not define it as an alpha operation the engine can ask for.
                refusal = "DOTPRODUCT3 as an alpha operation";
                return false;
        case D3DTOP_BLENDDIFFUSEALPHA: expr = "mix(" + a2 + ", " + a1 + ", vDiffuse.a)"; return true;
        case D3DTOP_BLENDTEXTUREALPHA: expr = "mix(" + a2 + ", " + a1 + ", stageTex.a)"; return true;
        case D3DTOP_BLENDFACTORALPHA: expr = "mix(" + a2 + ", " + a1 + ", TextureFactor.a)"; return true;
        case D3DTOP_BLENDCURRENTALPHA: expr = "mix(" + a2 + ", " + a1 + ", previousAlpha)"; return true;
        case D3DTOP_BLENDTEXTUREALPHAPM: expr = "(" + a1 + " + " + a2 + " * (1.0 - stageTex.a))"; return true;
        case D3DTOP_MODULATEALPHA_ADDCOLOR:
        case D3DTOP_MODULATECOLOR_ADDALPHA:
        case D3DTOP_MODULATEINVALPHA_ADDCOLOR:
        case D3DTOP_MODULATEINVCOLOR_ADDALPHA:
                expr = a1; return true;
        default:
                refusal = "a texture-stage alpha operation the GLES generator does not carry";
                return false;
        }
}

const char *compare_operator(RenderUInt32 function)
{
        switch (function) {
        case D3DCMP_NEVER: return "false";
        case D3DCMP_LESS: return "(alphaLevel < alphaReference)";
        case D3DCMP_EQUAL: return "(abs(alphaLevel - alphaReference) < 0.5)";
        case D3DCMP_LESSEQUAL: return "(alphaLevel <= alphaReference)";
        case D3DCMP_GREATER: return "(alphaLevel > alphaReference)";
        case D3DCMP_NOTEQUAL: return "(abs(alphaLevel - alphaReference) >= 0.5)";
        case D3DCMP_GREATEREQUAL: return "(alphaLevel >= alphaReference)";
        case D3DCMP_ALWAYS: return "true";
        default: return "false";
        }
}

const char *fog_expression(RenderUInt32 mode)
{
        switch (mode) {
        case D3DFOG_LINEAR: return "clamp((FogParameters.y - fogDepth) / max(FogParameters.y - FogParameters.x, 0.0001), 0.0, 1.0)";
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
        const bool has_point_size = has_bit(fvf, D3DFVF_PSIZE);
        const bool has_diffuse = has_bit(fvf, D3DFVF_DIFFUSE);
        const bool has_specular = has_bit(fvf, D3DFVF_SPECULAR);
        const bool lighting = description.LightingEnabled && !pretransformed;

        if (const char *position = GlesTexCoord::Position_Refusal(fvf)) {
                refusal = position;
                return false;
        }
        if (description.StageCount > MAXIMUM_VERTEX_STAGES) {
                refusal = "more vertex stages than the generator carries";
                return false;
        }
        if (description.LightCount > MAXIMUM_VERTEX_LIGHTS) {
                refusal = "more lights enabled than the generator carries";
                return false;
        }
        if (GlesTexCoord::Set_Count(fvf) > MAXIMUM_VERTEX_STAGES) {
                refusal = "more than four texture coordinate sets";
                return false;
        }
        if (description.SmokeGlow || description.SoftParticle || description.FireLook) {
                refusal = "a D3D11 sprite enhancement the GLES fixed-function generator does not carry";
                return false;
        }
        if (description.HemiAmbient && !description.LightingEnabled) {
                refusal = "a hemispheric ambient on an unlit draw";
                return false;
        }
        for (unsigned stage = 0; stage < description.StageCount; ++stage) {
                if (const char *transform = GlesTexCoord::Transform_Refusal(description.Stages[stage].TextureTransformFlags)) {
                        refusal = transform;
                        return false;
                }
        }
        for (unsigned light = 0; light < description.LightCount; ++light) {
                const RenderUInt32 type = description.Lights[light].Type;
                if (type != D3DLIGHT_DIRECTIONAL && type != D3DLIGHT_POINT && type != D3DLIGHT_SPOT) {
                        refusal = "a light type other than directional, point or spot";
                        return false;
                }
        }
        if (description.FogEnabled && description.FogVertexMode != D3DFOG_LINEAR
                && description.FogVertexMode != D3DFOG_EXP && description.FogVertexMode != D3DFOG_EXP2) {
                refusal = "a vertex fog mode other than linear, exp or exp2";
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
        append(text, "    vec4 PointSize;\n");
        append(text, "};\n\n");

        // A D3D9 render-target texture has v=0 at its top row.  GL stores a framebuffer's row 0 at
        // the bottom, so a texture the framebuffer wrote samples upside down unless V is flipped.
        // One lane per stage: the device sets it to 1 for a stage whose texture was written by a
        // framebuffer.  It is a uniform rather than program text because the same stage description
        // serves both an ordinary texture and a render target.  The vertex half carries it because
        // every render-target consumer in the engine (the bloom, the view filters and the smudge)
        // draws its quad with the fixed-function vertex pipeline.
        append(text, "uniform vec4 GlesStageVFlip;\n\n");

        // Inputs.
        append(text, "layout(location = 0) in %s aPosition;\n", pretransformed ? "vec4" : "vec3");
        if (has_normal && !pretransformed) append(text, "layout(location = 1) in vec3 aNormal;\n");
        if (has_point_size) append(text, "layout(location = 8) in float aPointSize;\n");
        if (has_diffuse) append(text, "layout(location = 2) in vec4 aDiffuse;\n");
        if (has_specular) append(text, "layout(location = 3) in vec4 aSpecular;\n");
        for (unsigned set = 0; set < GlesTexCoord::Set_Count(fvf) && set < MAXIMUM_VERTEX_STAGES; ++set) {
                append(text, "layout(location = %u) in %s aTexCoord%u;\n", 4 + set,
                        GlesTexCoord::Type_Name(GlesTexCoord::Set_Size(fvf, set)), set);
        }

        // Outputs, at the locations sdl3target.h gives each semantic.
        // Flat shading marks the colour varyings as flat (provoking-vertex, no interpolation).
        // GLES's flat convention provokes the last vertex; Gpu_Draw reverses each primitive's
        // index order for a flat draw so the last vertex is D3D9's first, and flips the front face
        // so culling keeps the same geometric faces.  Texture coordinates and fog stay interpolated.
        if (description.FlatShading) {
                append(text, "layout(location = %u) flat out vec4 vDiffuse;\n", LOC_DIFFUSE);
                append(text, "layout(location = %u) flat out vec4 vSpecular;\n", LOC_SPECULAR);
        } else {
                append(text, "layout(location = %u) out vec4 vDiffuse;\n", LOC_DIFFUSE);
                append(text, "layout(location = %u) out vec4 vSpecular;\n", LOC_SPECULAR);
        }
        for (unsigned stage = 0; stage < MAXIMUM_VERTEX_STAGES; ++stage) {
                append(text, "layout(location = %u) out vec2 vTexCoord%u;\n", LOC_TEX0 + stage, stage);
        }
        append(text, "layout(location = %u) out float vFog;\n\n", LOC_FOG);

        // D3D9 stores matrices by rows and applies them to row vectors: v' = v * M.  The uniform
        // carries M's rows, so the product is transpose(M) * v.  Reading rows[i] as a row and taking
        // dot(rows[i], v) computes M * v instead and transposes every transform, normal and texture
        // matrix in the fixed-function pipeline.
        append(text, "vec4 mul_rows(vec4 rows[4], vec4 v) {\n");
        append(text, "    return vec4(dot(vec4(rows[0].x, rows[1].x, rows[2].x, rows[3].x), v),\n");
        append(text, "                dot(vec4(rows[0].y, rows[1].y, rows[2].y, rows[3].y), v),\n");
        append(text, "                dot(vec4(rows[0].z, rows[1].z, rows[2].z, rows[3].z), v),\n");
        append(text, "                dot(vec4(rows[0].w, rows[1].w, rows[2].w, rows[3].w), v));\n");
        append(text, "}\n\n");

        append(text, "void main()\n{\n");
        append(text, "    vec4 position = %s;\n", pretransformed ? "aPosition" : "vec4(aPosition, 1.0)");
        append(text, "    vec4 viewPosition = mul_rows(WorldView, position);\n");
        if (pretransformed) {
                append(text, "    float reciprocalW = (position.w == 0.0) ? 1.0 : position.w;\n");
                append(text, "    float w = 1.0 / reciprocalW;\n");
                // D3D9's XYZRHW x/y are absolute screen coordinates and z is in [0,1].
                // ViewportInverse.zw carries the D3D viewport origin, and the half-pixel puts the
                // sample at the pixel centre GL uses; GL clip z is 2z-1.  The Y negation puts D3D's
                // top-left origin at GL's top edge.
                append(text, "    vec2 viewportRelative = position.xy - ViewportInverse.zw - vec2(0.5);\n");
                append(text, "    vec2 normalised = viewportRelative * ViewportInverse.xy;\n");
                append(text, "    gl_Position = vec4((normalised.x * 2.0 - 1.0) * w, (1.0 - normalised.y * 2.0) * w,\n");
                append(text, "                       (position.z * 2.0 - 1.0) * w, w);\n");
        } else {
                append(text, "    gl_Position = mul_rows(WorldViewProjection, position);\n");
                // The engine's projection maps depth to D3D9's [0,1] clip range; GL clips and maps
                // depth over [-1,1].  Without this the whole scene occupies the upper half of the
                // depth buffer and the near plane is not where D3D9 put it.
                append(text, "    gl_Position.z = gl_Position.z * 2.0 - gl_Position.w;\n");
        }
        // D3DFVF_PSIZE carries a per-vertex point size; without it D3D9 uses D3DRS_POINTSIZE.
        // gl_PointSize is ignored for non-point primitives.
        append(text, "    gl_PointSize = clamp(%s, PointSize.y, PointSize.z);\n", has_point_size ? "aPointSize" : "PointSize.x");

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
                        // The shared Vulkan/D3D11 reference (ffvertex.cpp) always normalizes the
                        // camera-space normal before lighting.  Leaving the transformed length here
                        // made a scaled mesh brighter or darker than the same mesh on Vulkan.
                        append(text, "    normal = normalize(mul_rows(NormalTransform, vec4(aNormal, 0.0)).xyz);\n");
                }
                append(text, "    vec3 eye = %s;\n", description.LocalViewer ? "normalize(-viewPosition.xyz)" : "vec3(0.0, 0.0, -1.0)");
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
                                append(text, "        lightVector = toLight / max(distance, 0.0001);\n");
                                append(text, "        attenuation = 1.0 / max(lightAttenuation.x + lightAttenuation.y * distance + lightAttenuation.z * distance * distance, 1.0e-6);\n");
                                append(text, "        if (lightAttenuation.w > 0.0 && distance > lightAttenuation.w) attenuation = 0.0;\n");
                                if (type == D3DLIGHT_SPOT) {
                                        append(text, "        float cosAngle = dot(-lightVector, normalize(lightDirection.xyz));\n");
                                        append(text, "        float spotFactor = clamp((cosAngle - lightSpot.y) / max(lightSpot.x - lightSpot.y, 0.0001), 0.0, 1.0);\n");
                                        append(text, "        attenuation *= pow(spotFactor, max(lightSpot.z, 0.0));\n");
                                }
                        }
                        append(text, "        float nDotL = max(dot(normal, lightVector), 0.0);\n");
                        append(text, "        ambientAccum += lightAmbient.rgb * attenuation;\n");
                        append(text, "        diffuseAccum += lightDiffuse.rgb * nDotL * attenuation;\n");
                        append(text, "        if (nDotL > 0.0) {\n");
                        append(text, "            vec3 halfway = normalize(lightVector + eye);\n");
                        append(text, "            specularAccum += lightSpecular.rgb * pow(max(dot(normal, halfway), 0.0), max(MaterialPower.x, 0.0)) * attenuation;\n");
                        append(text, "        }\n");
                        append(text, "    }\n");
                }
                if (description.HemiAmbient) {
                        append(text, "    vec3 sceneAmbient = GlobalAmbient.rgb * (1.0 + vec3(0.25, 0.30, 0.40) * dot(normalize(normal), MaterialPower.yzw));\n");
                } else {
                        append(text, "    vec3 sceneAmbient = GlobalAmbient.rgb;\n");
                }
                append(text, "    vec3 litAmbient = (%s).rgb * (sceneAmbient + ambientAccum);\n", ambientSource);
                append(text, "    vec3 litDiffuse = (%s).rgb * diffuseAccum;\n", diffuseSource);
                if (description.SpecularEnabled) {
                        append(text, "    vec3 litSpecular = (%s).rgb * specularAccum;\n", specularSource);
                } else {
                        append(text, "    vec3 litSpecular = vec3(0.0);\n");
                }
                append(text, "    vec3 emissive = (%s).rgb;\n", emissiveSource);
                append(text, "    vDiffuse = vec4(clamp(emissive + litAmbient + litDiffuse, 0.0, 1.0), (%s).a);\n", diffuseSource);
                append(text, "    vSpecular = vec4(clamp(litSpecular, 0.0, 1.0), 0.0);\n");
        } else {
                // D3D9 with lighting off takes the diffuse from the vertex colour where the format has
                // one and white otherwise; it does not fall back to the material.  The specular slot is
                // the vertex's own colour, or zero when the format has none.
                append(text, has_diffuse ? "    vDiffuse = vertexDiffuse;\n" : "    vDiffuse = vec4(1.0);\n");
                if (description.SpecularEnabled) {
                        append(text, has_specular ? "    vSpecular = vertexSpecular;\n" : "    vSpecular = vec4(0.0);\n");
                } else {
                        append(text, "    vSpecular = vec4(0.0);\n");
                }
        }

        bool needs_camera_normal = false;
        for (unsigned stage = 0; stage < description.StageCount && stage < MAXIMUM_VERTEX_STAGES; ++stage) {
                const GlesTexCoord::Mode mode = GlesTexCoord::Mode_Of(description.Stages[stage].TextureCoordinateIndex);
                if (mode == GlesTexCoord::CAMERA_NORMAL || mode == GlesTexCoord::CAMERA_REFLECTION) {
                        needs_camera_normal = true;
                }
        }

        // Texture coordinates, one output per stage.  D3DTSS_TEXCOORDINDEX says where the coordinate comes
        // from and D3DTSS_TEXTURETRANSFORMFLAGS what the stage matrix does to it; GlesTexCoord holds the
        // rules, so this only writes them out.  The camera-space normal the generated modes read is
        // declared once, and only when a stage asks for it.
        if (needs_camera_normal) {
                if (has_normal && !pretransformed) {
                        append(text, "    vec3 texCoordNormal = normalize(mul_rows(NormalTransform, vec4(aNormal, 0.0)).xyz);\n");
                } else {
                        // D3D9 has no normal to generate from here; the reference D3D9 program (ffvertex.cpp)
                        // declares the same (0, 0, 1) rather than refusing, so both backends draw the same
                        // flat environment colour for a mesh that forgot its normals.
                        append(text, "    vec3 texCoordNormal = vec3(0.0, 0.0, 1.0);\n");
                }
        }
        for (unsigned stage = 0; stage < MAXIMUM_VERTEX_STAGES; ++stage) {
                if (stage >= description.StageCount) {
                        append(text, "    vTexCoord%u = vec2(0.0);\n", stage);
                        continue;
                }
                const VertexStageDescription &source = description.Stages[stage];
                const GlesTexCoord::Mode mode = GlesTexCoord::Mode_Of(source.TextureCoordinateIndex);
                const unsigned set = GlesTexCoord::Set_Of(source.TextureCoordinateIndex);
                const unsigned count = GlesTexCoord::Count_Of(source.TextureTransformFlags);
                const unsigned available = GlesTexCoord::Set_Size(fvf, set);

                switch (mode) {
                case GlesTexCoord::PASSTHROUGH:
                        if (available == 0) {
                                // The format has no such set.  The engine does this on purpose - a shadow
                                // quad has a stage and no coordinates - and D3D9 reads zeroes there.
                                append(text, "    vec4 generated%u = vec4(0.0, 0.0, 0.0, 1.0);\n", stage);
                                break;
                        }
                        append(text, "    vec4 generated%u = vec4(aTexCoord%u%s%s);\n", stage, set,
                                GlesTexCoord::Swizzle(GlesTexCoord::Used(count, available), available),
                                GlesTexCoord::Tail(GlesTexCoord::Used(count, available)));
                        break;
                case GlesTexCoord::CAMERA_POSITION:
                case GlesTexCoord::CAMERA_NORMAL:
                case GlesTexCoord::CAMERA_REFLECTION: {
                        // A generated coordinate is (x, y, z, 1) whatever the COUNT, exactly as the
                        // shared Vulkan reference (ffvertex.cpp) writes it.  D3D9's texture matrix
                        // puts its translation in row 4, so the shroud's COUNT2 stage needs w = 1;
                        // padding it to (x, y, 1, 0) dropped the translation and sampled the wrong
                        // shroud texels, which left unexplored ground visible.
                        const char *expr = mode == GlesTexCoord::CAMERA_POSITION ? "viewPosition.xyz"
                                : mode == GlesTexCoord::CAMERA_NORMAL ? "texCoordNormal"
                                : description.LocalViewer ? "reflect(normalize(viewPosition.xyz), texCoordNormal)"
                                : "reflect(vec3(0.0, 0.0, 1.0), texCoordNormal)";
                        append(text, "    vec3 cameraCoord%u = %s;\n", stage, expr);
                        append(text, "    vec4 generated%u = vec4(cameraCoord%u, 1.0);\n", stage, stage);
                        break;
                }
                case GlesTexCoord::UNSUPPORTED:
                default: {
                        char reason[128];
                        snprintf(reason, sizeof(reason),
                                "a texture coordinate generated by mode 0x%08x (stage %u)",
                                (unsigned)(source.TextureCoordinateIndex & 0xFFFF0000u), stage);
                        refusal = reason;
                        return false;
                }
                }

                if (count != D3DTTFF_DISABLE) {
                        // The stage matrix is the bytes D3D9 hands its own fixed-function pipeline, applied
                        // with the operator every other matrix in this backend goes through (the vertex
                        // transform's), so a texture matrix and a world-view-projection are read alike.
                        append(text, "    generated%u = mul_rows(TextureMatrix[%u], generated%u);\n", stage, stage, stage);
                        if (GlesTexCoord::Projected(source.TextureTransformFlags)) {
                                // D3DTTFF_PROJECTED divides the first two components by the third, which is
                                // where the water's clip-space matrix puts w (its clipToTexture zeroes the
                                // fourth).  Same guard as the D3D9 profile's generator (ffvertex.cpp).
                                append(text, "    generated%u.xy /= max(generated%u.z, 0.0001);\n", stage, stage);
                        }
                }
                append(text, "    vTexCoord%u = vec2(generated%u.x, mix(generated%u.y, 1.0 - generated%u.y, "
                        "GlesStageVFlip[%u]));\n", stage, stage, stage, stage, stage);
        }

        // Fog.  D3DRS_RANGEFOGENABLE switches the vertex-fog distance from camera-space z to the
        // distance from the eye, which the reference D3D9 pipeline writes as sqrt(dot(cam, cam)).
        // A pretransformed vertex has no camera-space position, so the reference program leaves it
        // unfogged.
        if (description.FogEnabled && !pretransformed) {
                // D3D9's camera-space z is positive in front of the eye, which is the sign the
                // shared Vulkan/D3D11 reference (ffvertex.cpp) uses.  Negating it here made a
                // linear or exponential fog factor greater than one, so the fog never appeared.
                const char *fogDepth = description.RangeFog ? "length(viewPosition.xyz)" : "viewPosition.z";
                append(text, "    float fogDepth = %s;\n", fogDepth);
                append(text, "    vFog = %s;\n", fog_expression(description.FogVertexMode));
        } else {
                // A pretransformed vertex has no camera-space depth; D3D9's fixed-function program
                // writes 1.0 there rather than inventing one from the reciprocal w.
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
        if (description.StageCount > MAXIMUM_COMBINER_STAGES) {
                refusal = "more combiner stages than the generator carries";
                return false;
        }
        if (description.ShadowReceiving || description.SmokeGlow || description.SoftParticle
                || description.DrawEffect || description.FireLook || description.TeamGlow) {
                refusal = "a D3D11-only pixel effect the GLES fixed-function generator does not carry";
                return false;
        }
        if (description.PixelPipeline.AlphaToCoverage) {
                refusal = "alpha-to-coverage, which the GLES fixed-function generator does not carry";
                return false;
        }
        if (description.PixelPipeline.TerrainRelight) {
                refusal = "terrain relight, which the GLES fixed-function generator does not carry";
                return false;
        }
        if (description.PixelPipeline.AlphaTestEnabled
                && description.PixelPipeline.AlphaFunction != D3DCMP_NEVER
                && description.PixelPipeline.AlphaFunction != D3DCMP_LESS
                && description.PixelPipeline.AlphaFunction != D3DCMP_EQUAL
                && description.PixelPipeline.AlphaFunction != D3DCMP_LESSEQUAL
                && description.PixelPipeline.AlphaFunction != D3DCMP_GREATER
                && description.PixelPipeline.AlphaFunction != D3DCMP_NOTEQUAL
                && description.PixelPipeline.AlphaFunction != D3DCMP_GREATEREQUAL
                && description.PixelPipeline.AlphaFunction != D3DCMP_ALWAYS) {
                refusal = "an alpha comparison other than the D3DCMP values";
                return false;
        }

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

        // RAW 7.3: flat shading marks the colour varyings as flat (provoking-vertex, no
        // interpolation).  Texture coordinates and fog stay interpolated.
        if (description.FlatShading) {
                append(text, "layout(location = %u) flat in vec4 vDiffuse;\n", LOC_DIFFUSE);
                append(text, "layout(location = %u) flat in vec4 vSpecular;\n", LOC_SPECULAR);
        } else {
                append(text, "layout(location = %u) in vec4 vDiffuse;\n", LOC_DIFFUSE);
                append(text, "layout(location = %u) in vec4 vSpecular;\n", LOC_SPECULAR);
        }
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
                if (!texture_argument_valid(s.ColourArgument0) || !texture_argument_valid(s.ColourArgument1)
                        || !texture_argument_valid(s.ColourArgument2) || !texture_argument_valid(s.AlphaArgument0)
                        || !texture_argument_valid(s.AlphaArgument1) || !texture_argument_valid(s.AlphaArgument2)) {
                        refusal = "a texture-stage argument of no documented value";
                        return false;
                }
                const RenderUInt32 resultArgument = s.ResultArgument & D3DTA_SELECTMASK;
                // A zero-filled description is CURRENT: the D3D9 default, and what the engine's
                // direct description builders leave before they see a texture stage.
                if (resultArgument != 0 && resultArgument != D3DTA_CURRENT && resultArgument != D3DTA_TEMP) {
                        refusal = "a texture-stage result argument other than CURRENT or TEMP";
                        return false;
                }
                char constant[64];
                snprintf(constant, sizeof(constant), "vec4(%.6f, %.6f, %.6f, %.6f)",
                        (double)((s.Constant >> 16) & 0xFF) / 255.0,
                        (double)((s.Constant >> 8) & 0xFF) / 255.0,
                        (double)(s.Constant & 0xFF) / 255.0,
                        (double)((s.Constant >> 24) & 0xFF) / 255.0);
                const std::string c0 = colour_argument(s.ColourArgument0, false, constant);
                const std::string c1 = colour_argument(s.ColourArgument1, false, constant);
                const std::string c2 = colour_argument(s.ColourArgument2, false, constant);
                const std::string a0 = colour_argument(s.AlphaArgument0, true, constant);
                const std::string a1 = colour_argument(s.AlphaArgument1, true, constant);
                const std::string a2 = colour_argument(s.AlphaArgument2, true, constant);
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
                if (s.ColourOperation == D3DTOP_DOTPRODUCT3) {
                        // DOTPRODUCT3 replicates its sum to alpha too, whatever ALPHAOP says.
                        alphaExpr = dot3_expression("stageC1", "stageC2");
                } else if (!alpha_operation(s.AlphaOperation, "stageA0", "stageA1", "stageA2", alphaExpr, refusal)) {
                        return false;
                }
                // D3D9 clamps every stage before the next one reads D3DTA_CURRENT.  Carrying the raw
                // arithmetic forward makes MODULATE2X/ADD/MULTIPLYADD too bright and SUBTRACT/ADDSIGNED
                // too dark once a second stage reads them.
                if (resultArgument == D3DTA_TEMP) {
                        append(text, "        zhTemp = vec4(clamp(%s, 0.0, 1.0), clamp(%s, 0.0, 1.0));\n",
                                colourExpr.c_str(), alphaExpr.c_str());
                } else {
                        append(text, "        current.rgb = clamp(%s, 0.0, 1.0);\n", colourExpr.c_str());
                        append(text, "        current.a = clamp(%s, 0.0, 1.0);\n", alphaExpr.c_str());
                }
                append(text, "    }\n");
        }

        if (description.SpecularAdd) {
                append(text, "    current.rgb = clamp(current.rgb + vSpecular.rgb, 0.0, 1.0);\n");
        }
        // D3D9 applies fog before the alpha test.  The test reads only alpha and fog only changes
        // rgb, but the order is the pipeline's and keeping it makes the two programs comparable.
        if (description.PixelPipeline.FogEnabled) {
                append(text, "    current.rgb = mix(FogColour.rgb, current.rgb, clamp(vFog, 0.0, 1.0));\n");
        }
        if (description.PixelPipeline.AlphaTestEnabled) {
                append(text, "    float alphaLevel = floor(clamp(current.a, 0.0, 1.0) * 255.0 + 0.5);\n");
                append(text, "    float alphaReference = AlphaReference.x;\n");
                append(text, "    if (!(%s)) discard;\n", compare_operator(description.PixelPipeline.AlphaFunction));
        }
        append(text, "    outColor = current;\n");
        append(text, "}\n");
        return true;
}
