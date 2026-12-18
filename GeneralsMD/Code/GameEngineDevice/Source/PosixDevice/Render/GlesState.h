// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GPL section 7 apply: see LICENSE.md.

/*
** The GLES state cache: the one place that knows what the context currently holds.
**
** Every GL call that changes state - and every binding - goes through here, so a draw that asks for
** the state the previous draw left behind costs nothing.  Before this existed Apply_State() sent
** ~15 calls and Bind_Textures() ~25 more on every draw, almost all of them no-ops the driver still
** had to validate.
**
** Nothing is assumed about other callers: the cache is only correct as long as *all* GL work goes
** through it, so GlesResources binds textures, framebuffers and buffers through the same object,
** and Reset() forgets everything for a context that is new or was changed behind the cache's back.
**
** Entries have three states, not two: unknown (never set since the last Reset), enabled, disabled.
** An unknown entry always issues the call, so a fresh context is configured rather than assumed.
**
** The counters at the bottom are what the profiler reports: Cached_Calls() is how many GL calls the
** cache actually made, Suppressed_Calls() how many a "set it again" asked for and did not get.
*/

#pragma once

#ifndef GLESSTATE_H
#define GLESSTATE_H

#include "GlesApi.h"
#include "Platform/D3D9Posix.h"

#include <map>
#include <stddef.h>
#include <stdint.h>

class GlesState
{
public:
        explicit GlesState(GlesApi &api);

        /// Forgets every cached value.  Call after creating a context, after a context loss, and
        /// after any GL work that did not go through this object.
        void Reset();

        // --- capabilities and render state ------------------------------------------------
        void BlendEnabled(bool enabled);
        void BlendFuncSeparate(GLenum source, GLenum destination, GLenum sourceAlpha, GLenum destinationAlpha);
        void BlendEquationSeparate(GLenum equation, GLenum alphaEquation);
        /// D3DRS_BLENDFACTOR: the constant colour the BLENDFACTOR modes read.
        void BlendColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
        void DepthTest(bool enabled);
        void DepthFunc(GLenum function);
        void DepthMask(bool write);
        void StencilTest(bool enabled);
        /// D3D9's one-sided form: both faces receive the same function, operations and write mask.
        void StencilFunc(GLenum function, GLint reference, GLuint valueMask);
        void StencilOp(GLenum fail, GLenum depthFail, GLenum pass);
        void StencilWriteMask(GLuint mask);
        /// The two-sided form.  `face` is GL_FRONT or GL_BACK; D3D9's normal stencil registers are
        /// the clockwise/front face and its CCW_STENCIL registers are the counter-clockwise/back
        /// face.  The cache keeps the two faces separately, so a later one-sided draw restores both.
        void StencilFuncSeparate(GLenum face, GLenum function, GLint reference, GLuint valueMask);
        void StencilOpSeparate(GLenum face, GLenum fail, GLenum depthFail, GLenum pass);
        void StencilWriteMaskSeparate(GLenum face, GLuint mask);
        void CullFace(bool enabled, GLenum face);
        void FrontFace(GLenum winding);
        void ColorMask(bool red, bool green, bool blue, bool alpha);
        /// D3DRS_DITHERENABLE.  GLES has the same capability, though a driver may treat it as a no-op.
        void Dither(bool enabled);
        void PolygonOffset(bool enabled, GLfloat factor, GLfloat units);
        void Viewport(GLint x, GLint y, GLsizei width, GLsizei height);
        void DepthRange(GLfloat near, GLfloat far);
        void ScissorTest(bool enabled);
        void Scissor(GLint x, GLint y, GLsizei width, GLsizei height);
        void PixelStore(GLenum pname, GLint value);

        // --- bindings ----------------------------------------------------------------------
        void UseProgram(GLuint program);
        void BindFramebuffer(GLuint framebuffer);
        /// GL_ARRAY_BUFFER, GL_ELEMENT_ARRAY_BUFFER or GL_UNIFORM_BUFFER.
        void BindBuffer(GLenum target, GLuint buffer);
        /// A uniform block's buffer, by block index (the device's two constant blocks).
        void BindUniformBlock(GLuint index, GLuint buffer);
        /// glBindBufferRange(GL_UNIFORM_BUFFER, ...), cached by (buffer, offset, size).  A whole-buffer
        /// BindUniformBlock binding is the (buffer, 0, 0) entry of the same cache.
        void BindUniformRange(GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size);
        void ActiveTexture(GLint unit);
        /// Binds `name` to `unit` as a 2D texture, making the unit current.
        void BindTexture2D(GLint unit, GLuint name);
        /// The sampler object for one combination of filters and wrap modes, made on first use and shared
        /// by every unit that asks for the same combination, then bound to `unit`.  D3D9's sampler state is
        /// per stage and per texture independently; a texture object holds one set of parameters, so with
        /// only texture-side state two stages asking for different filters of one texture cannot both be
        /// honoured.  A sampler object per combination is that separation.
        void TextureParameters(GLint unit, GLuint name, GLint minFilter, GLint magFilter, GLint wrapS, GLint wrapT);
        /// The same, with the D3D9 sampler state that GLES expresses outside the four core filters:
        /// `maxAnisotropy` is 1 unless the anisotropic extension is present and the stage asks for
        /// more; `lodBias` and `minLod` are applied only when non-zero.
        void TextureParameters(GLint unit, GLuint name, GLint minFilter, GLint magFilter, GLint wrapS,
                GLint wrapT, GLint maxAnisotropy, GLfloat lodBias, GLfloat minLod, bool border = false,
                const GLfloat *borderColour = NULL);
        /// The context's extension answer, set when the resources object is made and after a context
        /// loss.  A false answer leaves D3DSAMP_MAXANISOTROPY at its GLES default of 1.
        void Set_Anisotropic_Supported(bool supported) { AnisotropicSupported = supported; }
        /// The context's GL_EXT_texture_border_clamp answer.  A false answer keeps a border address
        /// mode refused instead of quietly turning it into clamp-to-edge.
        void Set_Border_Clamp_Supported(bool supported) { BorderClampSupported = supported; }
        /// The four texels-a-texture-object parameters, set once when the object is made: what it samples
        /// as when no sampler is bound to its unit.
        void Texture_Object_Parameters(GLuint name, GLint minFilter, GLint magFilter, GLint wrapS, GLint wrapT);
        /// Deletes every sampler object, for the teardown of a context that is still current.
        void Release_Samplers();
        /// Leaves `unit` with no sampler object, so its texture's own parameters are what it samples with.
        /// A stage the draw left empty is cleared this way instead of keeping the previous draw's sampler.
        void Clear_Sampler(GLint unit);

        // --- vertex input ------------------------------------------------------------------
        /// The attribute locations the cache tracks.  A draw disables every location its layout
        /// does not use, so the device needs the same bound the cache's list ends at.
        enum { ATTRIBUTE_SLOTS = 16 };
        void EnableVertexAttribute(GLuint location, bool enabled);
        /// Records the whole attribute pointer as one unit: the same call for the same location and
        /// the same bound array buffer is the one that can be skipped.
        void VertexAttribPointer(GLuint location, GLint components, GLenum type, bool normalised,
                GLsizei stride, size_t offset, GLuint buffer);

        /// Names whose GL object was deleted, or is about to be re-made.  A cached binding to one of
        /// them can never be reused: GL may hand the same name out again for a different object.
        void ForgetTexture(GLuint name);
        void ForgetBuffer(GLuint name);
        void ForgetFramebuffer(GLuint name);
        void ForgetProgram(GLuint name);
        void ForgetSampler(GLuint name);

        /// Everything goes unknown, but the cache keeps its counters.
        void Forget_All_Bindings();
        /// The framebuffer binding was changed by GL work that did not go through this object (a
        /// blit names GL_READ_FRAMEBUFFER and GL_DRAW_FRAMEBUFFER itself), so it is unknown again.
        void Invalidate_Framebuffer() { Known &= ~(1u << KNOWN_FRAMEBUFFER); }

        // --- what it cost ----------------------------------------------------------------
        unsigned Cached_Calls() const { return Calls; }
        unsigned Suppressed_Calls() const { return Suppressed; }
        /// Issued calls by kind, for the profiler: draws and uploads are counted by their callers.
        unsigned State_Changes() const { return StateChanges; }
        unsigned Texture_Binds() const { return TextureBinds; }
        unsigned Unit_Switches() const { return UnitSwitches; }
        unsigned Program_Switches() const { return ProgramSwitches; }
        /// Sampler objects made so far: a shared one is not made twice.
        unsigned Samplers_Made() const { return SamplerMades; }
        /// How often a repeated sampler state was answered from the unit's last key without walking
        /// the sampler map, and how often the map was actually walked.
        unsigned Sampler_Key_Hits() const { return SamplerKeyHits; }
        unsigned Sampler_Map_Lookups() const { return SamplerMapLookups; }
        unsigned Target_Switches() const { return TargetSwitches; }
        /// The last viewport and scissor the cache was given, for the diagnostic record.
        GLsizei Viewport_Width() const { return ViewportWidth; }
        GLsizei Viewport_Height() const { return ViewportHeight; }
        GLsizei Scissor_Width() const { return ScissorWidth; }
        GLsizei Scissor_Height() const { return ScissorHeight; }
        void Reset_Counters();

private:

        enum { CAPABILITY_UNKNOWN = 0, CAPABILITY_DISABLED = 1, CAPABILITY_ENABLED = 2 };

        void Set_Capability(GLenum capability, bool enabled, unsigned bit);
        void Note(bool issued)
        {
                if (issued) {
                        ++Calls;
                        ++StateChanges;
                } else {
                        ++Suppressed;
                }
        }
        bool Known_Bit(unsigned bit) const { return (Known & (1u << bit)) != 0; }
        void Mark_Known(unsigned bit) { Known |= 1u << bit; }

        /// One sampler object's state, packed into the key that finds it again.
        struct SamplerKey
        {
                GLint MinFilter;
                GLint MagFilter;
                GLint WrapS;
                GLint WrapT;
                GLint MaxAnisotropy;
                GLfloat LodBias;
                GLfloat MinLod;
                bool Border;
                GLfloat BorderColour[4];
                bool operator==(const SamplerKey &other) const
                {
                        if (MinFilter != other.MinFilter || MagFilter != other.MagFilter
                                || WrapS != other.WrapS || WrapT != other.WrapT
                                || MaxAnisotropy != other.MaxAnisotropy || LodBias != other.LodBias
                                || MinLod != other.MinLod || Border != other.Border) {
                                return false;
                        }
                        for (int i = 0; i < 4; ++i) {
                                if (BorderColour[i] != other.BorderColour[i]) {
                                        return false;
                                }
                        }
                        return true;
                }
                bool operator<(const SamplerKey &other) const
                {
                        if (MinFilter != other.MinFilter) return MinFilter < other.MinFilter;
                        if (MagFilter != other.MagFilter) return MagFilter < other.MagFilter;
                        if (WrapS != other.WrapS) return WrapS < other.WrapS;
                        if (WrapT != other.WrapT) return WrapT < other.WrapT;
                        if (MaxAnisotropy != other.MaxAnisotropy) return MaxAnisotropy < other.MaxAnisotropy;
                        if (LodBias != other.LodBias) return LodBias < other.LodBias;
                        if (MinLod != other.MinLod) return MinLod < other.MinLod;
                        if (Border != other.Border) return Border < other.Border;
                        for (int i = 0; i < 4; ++i) {
                                if (BorderColour[i] != other.BorderColour[i]) {
                                        return BorderColour[i] < other.BorderColour[i];
                                }
                        }
                        return false;
                }
        };
        struct TextureEntry
        {
                GLint MinFilter;
                GLint MagFilter;
                GLint WrapS;
                GLint WrapT;
                bool Known;
        };
        struct AttributeEntry
        {
                bool EnabledKnown;
                bool Enabled;
                bool PointerKnown;
                GLuint Buffer;
                GLint Components;
                GLenum Type;
                GLboolean Normalised;
                GLsizei Stride;
                size_t Offset;
        };

        enum
        {
                CAPABILITY_BLEND = 0,
                CAPABILITY_DEPTH_TEST = 1,
                CAPABILITY_STENCIL_TEST = 2,
                CAPABILITY_CULL_FACE = 3,
                CAPABILITY_POLYGON_OFFSET = 4,
                CAPABILITY_SCISSOR_TEST = 5,
                CAPABILITY_DITHER = 6,
                CAPABILITY_COUNT = 7
        };
        enum
        {
                KNOWN_BLEND_FUNC = 0,
                KNOWN_BLEND_EQUATION,
                KNOWN_BLEND_COLOUR,
                KNOWN_DEPTH_FUNCTION,
                KNOWN_DEPTH_WRITE,
                KNOWN_STENCIL_FUNCTION,
                KNOWN_STENCIL_OPERATION,
                KNOWN_STENCIL_WRITE,
                KNOWN_BACK_STENCIL_FUNCTION,
                KNOWN_BACK_STENCIL_OPERATION,
                KNOWN_BACK_STENCIL_WRITE,
                KNOWN_CULL_FACE_MODE,
                KNOWN_FRONT_FACE,
                KNOWN_COLOUR_MASK,
                KNOWN_OFFSET,
                KNOWN_VIEWPORT,
                KNOWN_DEPTH_RANGE,
                KNOWN_SCISSOR,
                KNOWN_PROGRAM,
                KNOWN_FRAMEBUFFER,
                KNOWN_ARRAY_BUFFER,
                KNOWN_ELEMENT_BUFFER,
                KNOWN_UNIFORM_BUFFER,
                KNOWN_ACTIVE_UNIT,
                KNOWN_PACK_ALIGNMENT,
                KNOWN_UNPACK_ALIGNMENT,
                KNOWN_BITS
        };
        enum { TEXTURE_UNITS = 32 };

        GlesApi &Api;
        bool AnisotropicSupported;
        bool BorderClampSupported;
        unsigned Capabilities;
        uint32_t Known;

        GLenum BlendSource, BlendDestination, BlendSourceAlpha, BlendDestinationAlpha;
        GLenum BlendEquation, BlendAlphaEquation;
        GLfloat BlendColourRed, BlendColourGreen, BlendColourBlue, BlendColourAlpha;
        GLenum DepthFunction;
        bool DepthWrite;
        GLenum StencilFunction;
        GLint StencilReference;
        GLuint StencilValueMask, StencilWrite;
        GLenum StencilFail, StencilDepthFail, StencilPass;
        GLenum BackStencilFunction;
        GLint BackStencilReference;
        GLuint BackStencilValueMask, BackStencilWrite;
        GLenum BackStencilFail, BackStencilDepthFail, BackStencilPass;
        GLenum CullFaceMode;
        GLenum FrontFaceWinding;
        unsigned ColourMaskBits;
        GLfloat OffsetFactor, OffsetUnits;

        GLint ViewportX, ViewportY;
        GLsizei ViewportWidth, ViewportHeight;
        GLfloat DepthNear, DepthFar;
        GLint ScissorX, ScissorY;
        GLsizei ScissorWidth, ScissorHeight;

        GLuint Program;
        GLuint Framebuffer;
        GLuint ArrayBuffer;
        GLuint ElementArrayBuffer;
        GLuint UniformBuffer;
        GLint ActiveUnit;
        GLint PackAlignment;
        GLint UnpackAlignment;
        enum { UNIFORM_BLOCKS = 4 };
        bool UniformBlockKnown[UNIFORM_BLOCKS];
        GLuint UniformBlockBuffer[UNIFORM_BLOCKS];
        GLintptr UniformBlockOffset[UNIFORM_BLOCKS];
        GLsizeiptr UniformBlockSize[UNIFORM_BLOCKS];
        GLuint BoundTexture[TEXTURE_UNITS];
        bool TextureUnitKnown[TEXTURE_UNITS];

        std::map<GLuint, TextureEntry> Textures;        // per texture object, not per unit
        std::map<SamplerKey, GLuint> Samplers;           // one object per combination, shared by every unit
        std::map<GLuint, SamplerKey> SamplerStates;      // back the other way, for ForgetSampler
        GLuint BoundSampler[TEXTURE_UNITS];
        bool SamplerUnitKnown[TEXTURE_UNITS];
        /// The key the unit's bound sampler was chosen for.  A repeated draw compares this before
        /// walking the sampler map, which is one lookup per active stage per draw otherwise.
        SamplerKey BoundSamplerKey[TEXTURE_UNITS];
        bool BoundSamplerKeyKnown[TEXTURE_UNITS];
        AttributeEntry Attributes[ATTRIBUTE_SLOTS];

        unsigned Calls;
        unsigned Suppressed;
        unsigned StateChanges;
        unsigned TextureBinds;
        unsigned UnitSwitches;
        unsigned ProgramSwitches;
        unsigned TargetSwitches;
        unsigned SamplerMades;
        unsigned SamplerKeyHits;
        unsigned SamplerMapLookups;
};

// --- D3D9 state translation ------------------------------------------------------------
// Pure translation from D3D9 state values to GLES enums.  False means the value has no exact
// GLES equivalent; callers report that rather than substituting a default silently.
bool Gles_Translate_BlendFactor(RenderUInt32 blend, GLenum &factor);
/// D3D9's blend state as the four GLES factors, resolved together.  D3DBLEND_BOTHSRCALPHA and
/// D3DBLEND_BOTHINVSRCALPHA each name *both* the source and the destination factor (Microsoft's
/// D3DBLENDFACTOR documentation: (As, 1-As) and (1-As, As)), which a one-factor-at-a-time mapping
/// cannot express.  A BOTH* value in SRCBLEND sets both factors and DESTBLEND is not consulted;
/// a BOTH* value in DESTBLEND likewise sets both.  Every other value names only its own slot.
bool Gles_Translate_Blend_State(RenderUInt32 sourceState, RenderUInt32 destinationState,
        RenderUInt32 sourceAlphaState, RenderUInt32 destinationAlphaState,
        GLenum &source, GLenum &destination, GLenum &sourceAlpha, GLenum &destinationAlpha);
bool Gles_Translate_BlendEquation(RenderUInt32 equation, GLenum &mode);
bool Gles_Translate_DepthFunction(RenderUInt32 compare, GLenum &function);
/// D3D9's cull mode plus whether the draw reversed its primitive order.  D3D9's front face is
/// clockwise; a flat draw reverses the winding, so its front face is counter-clockwise.  The cull
/// face is chosen in that same front-face space, which preserves the faces D3D9 would keep.
bool Gles_Translate_Cull(RenderUInt32 cull, bool reversed, bool &enabled, GLenum &frontFace, GLenum &cullFace);
bool Gles_Translate_StencilOperation(RenderUInt32 operation, GLenum &op);
bool Gles_Translate_AddressMode(RenderUInt32 address, GLenum &mode);
/// The same, with GL_EXT_texture_border_clamp as an available answer for D3DTADDRESS_BORDER.
bool Gles_Translate_AddressMode(RenderUInt32 address, bool borderClampSupported, GLenum &mode);
/// D3DCOLOR (0xAARRGGBB) to the RGBA floats glSamplerParameterfv(GL_TEXTURE_BORDER_COLOR) takes.
void Gles_Translate_Border_Colour(RenderUInt32 colour, GLfloat out[4]);
bool Gles_Translate_TextureFilter(RenderUInt32 filter, bool mip, GLenum &mode);
/// D3D9's separate MINFILTER and MIPFILTER, as one GLES minification filter.  A texture whose chain
/// stops at level 0 must pass D3DTEXF_NONE as `mipFilter`, even if the sampler asks for mips: D3D9
/// clamps such a request to level 0, and an incomplete GLES chain would sample black instead.
bool Gles_Translate_MinFilter(RenderUInt32 minFilter, RenderUInt32 mipFilter, GLenum &mode);
/// D3DZB_FALSE/TRUE are exact; D3DZB_USEW has no GLES equivalent.
bool Gles_Translate_DepthTest(RenderUInt32 value, bool &enabled);
/// The default framebuffer's required depth/stencil bits for a D3D9 depth format.  False for a
/// format the GLES backend cannot store.
bool Gles_Depth_Format_Bits(RenderUInt32 format, unsigned &depthBits, bool &stencil);
/// D3D9's MAXANISOTROPY as a GLES level: 1 when the extension is absent, otherwise the requested
/// value clamped to the range a GLES sampler accepts (1..16).
GLint Gles_Translate_Anisotropy(RenderUInt32 requested, bool supported);
/// D3DSAMP_MIPMAPLODBIAS is a float stored in the DWORD's bits.
GLfloat Gles_Translate_LodBias(RenderUInt32 bits);
/// D3DRS_DEPTHBIAS is a float in the depth buffer's normalised [0,1] range, while glPolygonOffset's
/// `units` is a count of the smallest resolvable depth step (r, about 2^-bits).  GLES therefore
/// needs the D3D9 value multiplied by 2^bits; passing it through unchanged makes every depth bias
/// 16 million times too small on a D24 buffer and decals z-fight.  `depthBits` is the bound depth
/// buffer's resolution (16 or 24; 0 falls back to 24).
GLfloat Gles_Translate_Depth_Bias_Units(GLfloat bias, unsigned depthBits);

#endif // GLESSTATE_H
