// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GPL section 7 apply: see LICENSE.md.

// The GLES state cache.  See GlesState.h.

#include "GlesState.h"

#include <stdio.h>
#include <string.h>

GlesState::GlesState(GlesApi &api) :
        Api(api),
        AnisotropicSupported(false),
        BorderClampSupported(false),
        Capabilities(0),
        Known(0),
        BlendSource(0),
        BlendDestination(0),
        BlendSourceAlpha(0),
        BlendDestinationAlpha(0),
        BlendEquation(0),
        BlendAlphaEquation(0),
        BlendColourRed(0.0f),
        BlendColourGreen(0.0f),
        BlendColourBlue(0.0f),
        BlendColourAlpha(0.0f),
        DepthFunction(0),
        DepthWrite(false),
        StencilFunction(0),
        StencilReference(0),
        StencilValueMask(0),
        StencilWrite(0),
        StencilFail(0),
        StencilDepthFail(0),
        StencilPass(0),
        CullFaceMode(0),
        FrontFaceWinding(0),
        ColourMaskBits(0),
        OffsetFactor(0.0f),
        OffsetUnits(0.0f),
        ViewportX(0),
        ViewportY(0),
        ViewportWidth(0),
        ViewportHeight(0),
        DepthNear(0.0f),
        DepthFar(0.0f),
        ScissorX(0),
        ScissorY(0),
        ScissorWidth(0),
        ScissorHeight(0),
        Program(0),
        Framebuffer(0),
        ArrayBuffer(0),
        ElementArrayBuffer(0),
        UniformBuffer(0),
        ActiveUnit(0),
        PackAlignment(0),
        UnpackAlignment(0),
        Calls(0),
        Suppressed(0),
        SamplerMades(0),
        SamplerKeyHits(0),
        SamplerMapLookups(0)
{
        for (unsigned block = 0; block < UNIFORM_BLOCKS; ++block) {
                UniformBlockKnown[block] = false;
                UniformBlockBuffer[block] = 0;
                UniformBlockOffset[block] = 0;
                UniformBlockSize[block] = 0;
        }
        for (unsigned unit = 0; unit < TEXTURE_UNITS; ++unit) {
                BoundTexture[unit] = 0;
                TextureUnitKnown[unit] = false;
                BoundSamplerKeyKnown[unit] = false;
        }
        for (unsigned slot = 0; slot < ATTRIBUTE_SLOTS; ++slot) {
                Attributes[slot].EnabledKnown = false;
                Attributes[slot].Enabled = false;
                Attributes[slot].PointerKnown = false;
                Attributes[slot].Buffer = 0;
                Attributes[slot].Components = 0;
                Attributes[slot].Type = 0;
                Attributes[slot].Normalised = GL_FALSE;
                Attributes[slot].Stride = 0;
                Attributes[slot].Offset = 0;
        }
}

void GlesState::Reset()
{
        Capabilities = 0;
        Known = 0;
        for (unsigned unit = 0; unit < TEXTURE_UNITS; ++unit) {
                BoundTexture[unit] = 0;
                TextureUnitKnown[unit] = false;
        }
        for (unsigned slot = 0; slot < ATTRIBUTE_SLOTS; ++slot) {
                Attributes[slot].EnabledKnown = false;
                Attributes[slot].PointerKnown = false;
        }
        // Texture parameters belong to the objects, not to the context, but the objects are gone with
        // it; forgetting them makes the next upload re-apply them rather than skip them.
        Textures.clear();
        // The sampler objects died with the context.  Their names are forgotten, never deleted: a delete
        // would reach into the new context with a name the old one made.
        Samplers.clear();
        SamplerStates.clear();
        for (unsigned unit = 0; unit < TEXTURE_UNITS; ++unit) {
                BoundSampler[unit] = 0;
                SamplerUnitKnown[unit] = false;
                BoundSamplerKeyKnown[unit] = false;
        }
        // Uniform-block bindings are context state too.  They are tracked outside `Known`, so
        // leaving them set would make BindUniformBlock skip the call in the new context.
        for (unsigned block = 0; block < UNIFORM_BLOCKS; ++block) {
                UniformBlockKnown[block] = false;
                UniformBlockBuffer[block] = 0;
                UniformBlockOffset[block] = 0;
                UniformBlockSize[block] = 0;
        }
}

void GlesState::Forget_All_Bindings()
{
        Known = 0;
        for (unsigned unit = 0; unit < TEXTURE_UNITS; ++unit) {
                SamplerUnitKnown[unit] = false;
                BoundSamplerKeyKnown[unit] = false;
                TextureUnitKnown[unit] = false;
        }
        for (unsigned block = 0; block < UNIFORM_BLOCKS; ++block) {
                UniformBlockKnown[block] = false;
        }
        for (unsigned unit = 0; unit < TEXTURE_UNITS; ++unit) {
                TextureUnitKnown[unit] = false;
        }
        for (unsigned slot = 0; slot < ATTRIBUTE_SLOTS; ++slot) {
                Attributes[slot].PointerKnown = false;
        }
}

void GlesState::Reset_Counters()
{
        Calls = 0;
        Suppressed = 0;
        StateChanges = 0;
        TextureBinds = 0;
        UnitSwitches = 0;
        ProgramSwitches = 0;
        TargetSwitches = 0;
        SamplerMades = 0;
        SamplerKeyHits = 0;
        SamplerMapLookups = 0;
}

void GlesState::Set_Capability(GLenum capability, bool enabled, unsigned bit)
{
        const unsigned shift = bit * 2;
        const unsigned state = Capabilities >> shift;
        if ((state & 3u) == (enabled ? CAPABILITY_ENABLED : CAPABILITY_DISABLED)) {
                Note(false);
                return;
        }
        if (enabled) {
                Api.Enable(capability);
        } else {
                Api.Disable(capability);
        }
        Capabilities = (Capabilities & ~(3u << shift)) | ((enabled ? CAPABILITY_ENABLED : CAPABILITY_DISABLED) << shift);
        Note(true);
}

void GlesState::BlendEnabled(bool enabled)
{
        Set_Capability(GL_BLEND, enabled, CAPABILITY_BLEND);
}

void GlesState::BlendFuncSeparate(GLenum source, GLenum destination, GLenum sourceAlpha, GLenum destinationAlpha)
{
        if (Known_Bit(KNOWN_BLEND_FUNC) && BlendSource == source && BlendDestination == destination
                && BlendSourceAlpha == sourceAlpha && BlendDestinationAlpha == destinationAlpha) {
                Note(false);
                return;
        }
        Api.BlendFuncSeparate(source, destination, sourceAlpha, destinationAlpha);
        BlendSource = source;
        BlendDestination = destination;
        BlendSourceAlpha = sourceAlpha;
        BlendDestinationAlpha = destinationAlpha;
        Mark_Known(KNOWN_BLEND_FUNC);
        Note(true);
}

void GlesState::BlendEquationSeparate(GLenum equation, GLenum alphaEquation)
{
        if (Known_Bit(KNOWN_BLEND_EQUATION) && BlendEquation == equation && BlendAlphaEquation == alphaEquation) {
                Note(false);
                return;
        }
        Api.BlendEquationSeparate(equation, alphaEquation);
        BlendEquation = equation;
        BlendAlphaEquation = alphaEquation;
        Mark_Known(KNOWN_BLEND_EQUATION);
        Note(true);
}

void GlesState::BlendColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha)
{
        if (Known_Bit(KNOWN_BLEND_COLOUR) && BlendColourRed == red && BlendColourGreen == green
                && BlendColourBlue == blue && BlendColourAlpha == alpha) {
                Note(false);
                return;
        }
        if (Api.BlendColor != NULL) {
                Api.BlendColor(red, green, blue, alpha);
        }
        BlendColourRed = red;
        BlendColourGreen = green;
        BlendColourBlue = blue;
        BlendColourAlpha = alpha;
        Mark_Known(KNOWN_BLEND_COLOUR);
        Note(true);
}

void GlesState::DepthTest(bool enabled)
{
        Set_Capability(GL_DEPTH_TEST, enabled, CAPABILITY_DEPTH_TEST);
}

void GlesState::DepthFunc(GLenum function)
{
        if (Known_Bit(KNOWN_DEPTH_FUNCTION) && DepthFunction == function) {
                Note(false);
                return;
        }
        Api.DepthFunc(function);
        DepthFunction = function;
        Mark_Known(KNOWN_DEPTH_FUNCTION);
        Note(true);
}

void GlesState::DepthMask(bool write)
{
        if (Known_Bit(KNOWN_DEPTH_WRITE) && DepthWrite == write) {
                Note(false);
                return;
        }
        Api.DepthMask(write ? GL_TRUE : GL_FALSE);
        DepthWrite = write;
        Mark_Known(KNOWN_DEPTH_WRITE);
        Note(true);
}

void GlesState::StencilTest(bool enabled)
{
        Set_Capability(GL_STENCIL_TEST, enabled, CAPABILITY_STENCIL_TEST);
}

void GlesState::StencilFunc(GLenum function, GLint reference, GLuint valueMask)
{
        if (Known_Bit(KNOWN_STENCIL_FUNCTION) && Known_Bit(KNOWN_BACK_STENCIL_FUNCTION)
                && StencilFunction == function && StencilReference == reference
                && StencilValueMask == valueMask && BackStencilFunction == function
                && BackStencilReference == reference && BackStencilValueMask == valueMask) {
                Note(false);
                return;
        }
        Api.StencilFuncSeparate(GL_FRONT_AND_BACK, function, reference, valueMask);
        StencilFunction = BackStencilFunction = function;
        StencilReference = BackStencilReference = reference;
        StencilValueMask = BackStencilValueMask = valueMask;
        Mark_Known(KNOWN_STENCIL_FUNCTION);
        Mark_Known(KNOWN_BACK_STENCIL_FUNCTION);
        Note(true);
}

void GlesState::StencilOp(GLenum fail, GLenum depthFail, GLenum pass)
{
        if (Known_Bit(KNOWN_STENCIL_OPERATION) && Known_Bit(KNOWN_BACK_STENCIL_OPERATION)
                && StencilFail == fail && StencilDepthFail == depthFail && StencilPass == pass
                && BackStencilFail == fail && BackStencilDepthFail == depthFail
                && BackStencilPass == pass) {
                Note(false);
                return;
        }
        Api.StencilOpSeparate(GL_FRONT_AND_BACK, fail, depthFail, pass);
        StencilFail = BackStencilFail = fail;
        StencilDepthFail = BackStencilDepthFail = depthFail;
        StencilPass = BackStencilPass = pass;
        Mark_Known(KNOWN_STENCIL_OPERATION);
        Mark_Known(KNOWN_BACK_STENCIL_OPERATION);
        Note(true);
}

void GlesState::StencilWriteMask(GLuint mask)
{
        if (Known_Bit(KNOWN_STENCIL_WRITE) && Known_Bit(KNOWN_BACK_STENCIL_WRITE)
                && StencilWrite == mask && BackStencilWrite == mask) {
                Note(false);
                return;
        }
        Api.StencilMaskSeparate(GL_FRONT_AND_BACK, mask);
        StencilWrite = BackStencilWrite = mask;
        Mark_Known(KNOWN_STENCIL_WRITE);
        Mark_Known(KNOWN_BACK_STENCIL_WRITE);
        Note(true);
}

void GlesState::StencilFuncSeparate(GLenum face, GLenum function, GLint reference, GLuint valueMask)
{
        const bool front = face != GL_BACK;
        const uint32_t bit = front ? (1u << KNOWN_STENCIL_FUNCTION) : (1u << KNOWN_BACK_STENCIL_FUNCTION);
        GLenum &cachedFunction = front ? StencilFunction : BackStencilFunction;
        GLint &cachedReference = front ? StencilReference : BackStencilReference;
        GLuint &cachedMask = front ? StencilValueMask : BackStencilValueMask;
        if ((Known & bit) && cachedFunction == function && cachedReference == reference
                && cachedMask == valueMask) {
                Note(false);
                return;
        }
        Api.StencilFuncSeparate(front ? GL_FRONT : GL_BACK, function, reference, valueMask);
        cachedFunction = function;
        cachedReference = reference;
        cachedMask = valueMask;
        Known |= bit;
        Note(true);
}

void GlesState::StencilOpSeparate(GLenum face, GLenum fail, GLenum depthFail, GLenum pass)
{
        const bool front = face != GL_BACK;
        const uint32_t bit = front ? (1u << KNOWN_STENCIL_OPERATION)
                : (1u << KNOWN_BACK_STENCIL_OPERATION);
        GLenum &cachedFail = front ? StencilFail : BackStencilFail;
        GLenum &cachedDepthFail = front ? StencilDepthFail : BackStencilDepthFail;
        GLenum &cachedPass = front ? StencilPass : BackStencilPass;
        if ((Known & bit) && cachedFail == fail && cachedDepthFail == depthFail && cachedPass == pass) {
                Note(false);
                return;
        }
        Api.StencilOpSeparate(front ? GL_FRONT : GL_BACK, fail, depthFail, pass);
        cachedFail = fail;
        cachedDepthFail = depthFail;
        cachedPass = pass;
        Known |= bit;
        Note(true);
}

void GlesState::StencilWriteMaskSeparate(GLenum face, GLuint mask)
{
        const bool front = face != GL_BACK;
        const uint32_t bit = front ? (1u << KNOWN_STENCIL_WRITE) : (1u << KNOWN_BACK_STENCIL_WRITE);
        GLuint &cached = front ? StencilWrite : BackStencilWrite;
        if ((Known & bit) && cached == mask) {
                Note(false);
                return;
        }
        Api.StencilMaskSeparate(front ? GL_FRONT : GL_BACK, mask);
        cached = mask;
        Known |= bit;
        Note(true);
}

void GlesState::CullFace(bool enabled, GLenum face)
{
        Set_Capability(GL_CULL_FACE, enabled, CAPABILITY_CULL_FACE);
        if (!enabled) {
                return;
        }
        if (Known_Bit(KNOWN_CULL_FACE_MODE) && CullFaceMode == face) {
                Note(false);
                return;
        }
        Api.CullFace(face);
        CullFaceMode = face;
        Mark_Known(KNOWN_CULL_FACE_MODE);
        Note(true);
}

void GlesState::FrontFace(GLenum winding)
{
        if (Known_Bit(KNOWN_FRONT_FACE) && FrontFaceWinding == winding) {
                Note(false);
                return;
        }
        Api.FrontFace(winding);
        FrontFaceWinding = winding;
        Mark_Known(KNOWN_FRONT_FACE);
        Note(true);
}

void GlesState::ColorMask(bool red, bool green, bool blue, bool alpha)
{
        const unsigned bits = (red ? 1u : 0u) | (green ? 2u : 0u) | (blue ? 4u : 0u) | (alpha ? 8u : 0u);
        if (Known_Bit(KNOWN_COLOUR_MASK) && ColourMaskBits == bits) {
                Note(false);
                return;
        }
        Api.ColorMask(red ? GL_TRUE : GL_FALSE, green ? GL_TRUE : GL_FALSE, blue ? GL_TRUE : GL_FALSE,
                alpha ? GL_TRUE : GL_FALSE);
        ColourMaskBits = bits;
        Mark_Known(KNOWN_COLOUR_MASK);
        Note(true);
}

void GlesState::Dither(bool enabled)
{
        Set_Capability(GL_DITHER, enabled, CAPABILITY_DITHER);
}

void GlesState::PolygonOffset(bool enabled, GLfloat factor, GLfloat units)
{
        Set_Capability(GL_POLYGON_OFFSET_FILL, enabled, CAPABILITY_POLYGON_OFFSET);
        if (!enabled) {
                return;
        }
        if (Known_Bit(KNOWN_OFFSET) && OffsetFactor == factor && OffsetUnits == units) {
                Note(false);
                return;
        }
        Api.PolygonOffset(factor, units);
        OffsetFactor = factor;
        OffsetUnits = units;
        Mark_Known(KNOWN_OFFSET);
        Note(true);
}

void GlesState::Viewport(GLint x, GLint y, GLsizei width, GLsizei height)
{
        if (Known_Bit(KNOWN_VIEWPORT) && ViewportX == x && ViewportY == y && ViewportWidth == width
                && ViewportHeight == height) {
                Note(false);
                return;
        }
        Api.Viewport(x, y, width, height);
        ViewportX = x;
        ViewportY = y;
        ViewportWidth = width;
        ViewportHeight = height;
        Mark_Known(KNOWN_VIEWPORT);
        Note(true);
}

void GlesState::DepthRange(GLfloat near, GLfloat far)
{
        if (Known_Bit(KNOWN_DEPTH_RANGE) && DepthNear == near && DepthFar == far) {
                Note(false);
                return;
        }
        Api.DepthRangef(near, far);
        DepthNear = near;
        DepthFar = far;
        Mark_Known(KNOWN_DEPTH_RANGE);
        Note(true);
}

void GlesState::ScissorTest(bool enabled)
{
        Set_Capability(GL_SCISSOR_TEST, enabled, CAPABILITY_SCISSOR_TEST);
}

void GlesState::Scissor(GLint x, GLint y, GLsizei width, GLsizei height)
{
        if (Known_Bit(KNOWN_SCISSOR) && ScissorX == x && ScissorY == y && ScissorWidth == width
                && ScissorHeight == height) {
                Note(false);
                return;
        }
        Api.Scissor(x, y, width, height);
        ScissorX = x;
        ScissorY = y;
        ScissorWidth = width;
        ScissorHeight = height;
        Mark_Known(KNOWN_SCISSOR);
        Note(true);
}

void GlesState::PixelStore(GLenum pname, GLint value)
{
        unsigned bit = KNOWN_BITS;
        GLint *cached = NULL;
        if (pname == GL_PACK_ALIGNMENT) {
                bit = KNOWN_PACK_ALIGNMENT;
                cached = &PackAlignment;
        } else if (pname == GL_UNPACK_ALIGNMENT) {
                bit = KNOWN_UNPACK_ALIGNMENT;
                cached = &UnpackAlignment;
        }
        if (cached == NULL) {
                Api.PixelStorei(pname, value);
                ++Calls;
                return;
        }
        if (Known_Bit(bit) && *cached == value) {
                Note(false);
                return;
        }
        Api.PixelStorei(pname, value);
        *cached = value;
        Mark_Known(bit);
        Note(true);
}

void GlesState::UseProgram(GLuint program)
{
        if (Known_Bit(KNOWN_PROGRAM) && Program == program) {
                Note(false);
                return;
        }
        Api.UseProgram(program);
        Program = program;
        Mark_Known(KNOWN_PROGRAM);
        ++ProgramSwitches;
        Note(true);
}

void GlesState::BindFramebuffer(GLuint framebuffer)
{
        if (Known_Bit(KNOWN_FRAMEBUFFER) && Framebuffer == framebuffer) {
                Note(false);
                return;
        }
        Api.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        Framebuffer = framebuffer;
        Mark_Known(KNOWN_FRAMEBUFFER);
        ++TargetSwitches;


        Note(true);
}

void GlesState::BindBuffer(GLenum target, GLuint buffer)
{
        unsigned bit = KNOWN_BITS;
        GLuint *cached = NULL;
        if (target == GL_ARRAY_BUFFER) {
                bit = KNOWN_ARRAY_BUFFER;
                cached = &ArrayBuffer;
        } else if (target == GL_ELEMENT_ARRAY_BUFFER) {
                bit = KNOWN_ELEMENT_BUFFER;
                cached = &ElementArrayBuffer;
        } else if (target == GL_UNIFORM_BUFFER) {
                bit = KNOWN_UNIFORM_BUFFER;
                cached = &UniformBuffer;
        }
        if (cached == NULL) {
                Api.BindBuffer(target, buffer);
                ++Calls;
                return;
        }
        if (Known_Bit(bit) && *cached == buffer) {
                Note(false);
                return;
        }
        Api.BindBuffer(target, buffer);
        *cached = buffer;
        Mark_Known(bit);


        Note(true);
}

void GlesState::BindUniformBlock(GLuint index, GLuint buffer)
{
        if (index < UNIFORM_BLOCKS) {
                if (UniformBlockKnown[index] && UniformBlockBuffer[index] == buffer
                        && UniformBlockOffset[index] == 0 && UniformBlockSize[index] == 0) {
                        Note(false);
                        return;
                }
                UniformBlockKnown[index] = true;
                UniformBlockBuffer[index] = buffer;
                UniformBlockOffset[index] = 0;
                UniformBlockSize[index] = 0;
        }
        Api.BindBufferBase(GL_UNIFORM_BUFFER, index, buffer);
        Note(true);
}

void GlesState::BindUniformRange(GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size)
{
        if (Api.BindBufferRange == NULL || size <= 0) {
                BindUniformBlock(index, buffer);
                return;
        }
        if (index < UNIFORM_BLOCKS) {
                if (UniformBlockKnown[index] && UniformBlockBuffer[index] == buffer
                        && UniformBlockOffset[index] == offset && UniformBlockSize[index] == size) {
                        Note(false);
                        return;
                }
                UniformBlockKnown[index] = true;
                UniformBlockBuffer[index] = buffer;
                UniformBlockOffset[index] = offset;
                UniformBlockSize[index] = size;
        }
        Api.BindBufferRange(GL_UNIFORM_BUFFER, index, buffer, offset, size);
        Note(true);
}

void GlesState::ActiveTexture(GLint unit)
{
        if (Known_Bit(KNOWN_ACTIVE_UNIT) && ActiveUnit == unit) {
                Note(false);
                return;
        }
        Api.ActiveTexture((GLenum)(GL_TEXTURE0 + unit));
        ActiveUnit = unit;
        Mark_Known(KNOWN_ACTIVE_UNIT);
        ++UnitSwitches;
        Note(true);
}

void GlesState::BindTexture2D(GLint unit, GLuint name)
{
        if (unit < 0 || unit >= TEXTURE_UNITS) {
                ActiveTexture(unit);
                Api.BindTexture(GL_TEXTURE_2D, name);
                ++Calls;
                return;
        }
        ActiveTexture(unit);
        if (TextureUnitKnown[unit] && BoundTexture[unit] == name) {
                Note(false);
                return;
        }
        Api.BindTexture(GL_TEXTURE_2D, name);
        BoundTexture[unit] = name;
        TextureUnitKnown[unit] = true;
        ++TextureBinds;


        Note(true);
}

void GlesState::TextureParameters(GLint unit, GLuint name, GLint minFilter, GLint magFilter, GLint wrapS, GLint wrapT)
{
        TextureParameters(unit, name, minFilter, magFilter, wrapS, wrapT, 1, 0.0f, 0.0f);
}

void GlesState::TextureParameters(GLint unit, GLuint name, GLint minFilter, GLint magFilter, GLint wrapS,
        GLint wrapT, GLint maxAnisotropy, GLfloat lodBias, GLfloat minLod, bool border,
        const GLfloat *borderColour)
{
        if (name == 0) {
                // A stage with no texture samples nothing, so its sampler state decides nothing.
                Note(false);
                return;
        }
        if (maxAnisotropy < 1 || !AnisotropicSupported) {
                // The key is what the sampler really holds: without the extension a requested value
                // is 1, not a number GLES was asked for and ignored.
                maxAnisotropy = 1;
        }
        if (!BorderClampSupported || Api.SamplerParameterfv == NULL) {
                border = false;
        }
        if (lodBias != 0.0f) {
                // GLES has no LOD bias in the sampler state: glSamplerParameter{f} answers
                // GL_TEXTURE_LOD_BIAS with GL_INVALID_ENUM and refuses the draw that set it.  The
                // engine asks for one only through the commented-out call in DX8Wrapper, so the key
                // records the zero the sampler really holds.
                static bool said = false;
                if (!said) {
                        said = true;
                        fprintf(stderr, "GlesState: a D3DSAMP_MIPMAPLODBIAS of %g has no GLES sampler "
                                "equivalent; ignored\n", (double)lodBias);
                }
                lodBias = 0.0f;
        }
        SamplerKey key;
        key.MinFilter = minFilter;
        key.MagFilter = magFilter;
        key.WrapS = wrapS;
        key.WrapT = wrapT;
        key.MaxAnisotropy = maxAnisotropy;
        key.LodBias = lodBias;
        key.MinLod = minLod;
        key.Border = border;
        for (int i = 0; i < 4; ++i) {
                key.BorderColour[i] = border && borderColour != NULL ? borderColour[i] : 0.0f;
        }
        if (unit >= 0 && unit < TEXTURE_UNITS && BoundSamplerKeyKnown[unit]
                && BoundSamplerKey[unit] == key) {
                ++SamplerKeyHits;
                Note(false);
                return;
        }
        ++SamplerMapLookups;
        GLuint sampler = 0;
        std::map<SamplerKey, GLuint>::iterator it = Samplers.find(key);
        if (it != Samplers.end()) {
                sampler = it->second;
        } else {
                Api.GenSamplers(1, &sampler);
                Api.SamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, minFilter);
                Api.SamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, magFilter);
                Api.SamplerParameteri(sampler, GL_TEXTURE_WRAP_S, wrapS);
                Api.SamplerParameteri(sampler, GL_TEXTURE_WRAP_T, wrapT);
                unsigned parameterCalls = 4;
                if (AnisotropicSupported && maxAnisotropy > 1 && Api.SamplerParameteri != NULL) {
                        Api.SamplerParameteri(sampler, GL_TEXTURE_MAX_ANISOTROPY_EXT, maxAnisotropy);
                        ++parameterCalls;
                }
                if (Api.SamplerParameterf != NULL) {
                        Api.SamplerParameterf(sampler, GL_TEXTURE_MIN_LOD, minLod);
                        ++parameterCalls;
                }
                if (border && Api.SamplerParameterfv != NULL) {
                        Api.SamplerParameterfv(sampler, GL_TEXTURE_BORDER_COLOR, key.BorderColour);
                        ++parameterCalls;
                }
                Samplers[key] = sampler;
                SamplerStates[sampler] = key;
                ++SamplerMades;
                Calls += parameterCalls;
                StateChanges += parameterCalls;
        }
        if (unit < 0 || unit >= TEXTURE_UNITS) {
                // Beyond the units the cache knows: bind it and count it, but cache nothing.
                Api.BindSampler((GLuint)unit, sampler);
                ++Calls;
                ++StateChanges;
                return;
        }
        if (SamplerUnitKnown[unit] && BoundSampler[unit] == sampler) {
                Note(false);
                return;
        }
        Api.BindSampler((GLuint)unit, sampler);
        BoundSampler[unit] = sampler;
        BoundSamplerKey[unit] = key;
        BoundSamplerKeyKnown[unit] = true;
        SamplerUnitKnown[unit] = true;

        Note(true);
}

void GlesState::EnableVertexAttribute(GLuint location, bool enabled)
{
        if (location >= ATTRIBUTE_SLOTS) {
                if (enabled) {
                        Api.EnableVertexAttribArray(location);
                } else {
                        Api.DisableVertexAttribArray(location);
                }
                ++Calls;
                return;
        }
        AttributeEntry &entry = Attributes[location];
        if (entry.EnabledKnown && entry.Enabled == enabled) {
                Note(false);
                return;
        }
        if (enabled) {
                Api.EnableVertexAttribArray(location);
        } else {
                Api.DisableVertexAttribArray(location);
        }
        entry.Enabled = enabled;
        entry.EnabledKnown = true;
        Note(true);
}

void GlesState::VertexAttribPointer(GLuint location, GLint components, GLenum type, bool normalised,
        GLsizei stride, size_t offset, GLuint buffer)
{
        if (location >= ATTRIBUTE_SLOTS) {
                Api.VertexAttribPointer(location, components, type, normalised ? GL_TRUE : GL_FALSE, stride,
                        (const void *)(uintptr_t)offset);
                ++Calls;
                return;
        }
        AttributeEntry &entry = Attributes[location];
        const GLboolean flag = normalised ? GL_TRUE : GL_FALSE;
        if (entry.PointerKnown && entry.Buffer == buffer && entry.Components == components && entry.Type == type
                && entry.Normalised == flag && entry.Stride == stride && entry.Offset == offset) {
                Note(false);
                return;
        }
        // The pointer records whatever buffer is bound to GL_ARRAY_BUFFER, so the cache has to know
        // the binding really is the one the caller names before it may skip the call.
        if (!Known_Bit(KNOWN_ARRAY_BUFFER) || ArrayBuffer != buffer) {
                BindBuffer(GL_ARRAY_BUFFER, buffer);
        }
        Api.VertexAttribPointer(location, components, type, flag, stride, (const void *)(uintptr_t)offset);
        entry.Buffer = buffer;
        entry.Components = components;
        entry.Type = type;
        entry.Normalised = flag;
        entry.Stride = stride;
        entry.Offset = offset;
        entry.PointerKnown = true;
        Note(true);
}

void GlesState::ForgetTexture(GLuint name)
{
        Textures.erase(name);
        for (unsigned unit = 0; unit < TEXTURE_UNITS; ++unit) {
                if (TextureUnitKnown[unit] && BoundTexture[unit] == name) {
                        TextureUnitKnown[unit] = false;
                }
        }
}

void GlesState::ForgetBuffer(GLuint name)
{
        if (Known_Bit(KNOWN_ARRAY_BUFFER) && ArrayBuffer == name) {
                Known &= ~(1u << KNOWN_ARRAY_BUFFER);
        }
        if (Known_Bit(KNOWN_ELEMENT_BUFFER) && ElementArrayBuffer == name) {
                Known &= ~(1u << KNOWN_ELEMENT_BUFFER);
        }
        if (Known_Bit(KNOWN_UNIFORM_BUFFER) && UniformBuffer == name) {
                Known &= ~(1u << KNOWN_UNIFORM_BUFFER);
        }
        for (unsigned index = 0; index < UNIFORM_BLOCKS; ++index) {
                if (UniformBlockKnown[index] && UniformBlockBuffer[index] == name) {
                        UniformBlockKnown[index] = false;
                }
        }
        for (unsigned slot = 0; slot < ATTRIBUTE_SLOTS; ++slot) {
                if (Attributes[slot].PointerKnown && Attributes[slot].Buffer == name) {
                        Attributes[slot].PointerKnown = false;
                }
        }
}

void GlesState::ForgetFramebuffer(GLuint name)
{
        if (Known_Bit(KNOWN_FRAMEBUFFER) && Framebuffer == name) {
                Known &= ~(1u << KNOWN_FRAMEBUFFER);
        }
}

void GlesState::ForgetSampler(GLuint name)
{
        std::map<GLuint, SamplerKey>::iterator state = SamplerStates.find(name);
        if (state != SamplerStates.end()) {
                Samplers.erase(state->second);
                SamplerStates.erase(state);
        }
        for (unsigned unit = 0; unit < TEXTURE_UNITS; ++unit) {
                if (SamplerUnitKnown[unit] && BoundSampler[unit] == name) {
                        SamplerUnitKnown[unit] = false;
                        BoundSamplerKeyKnown[unit] = false;
                }
        }
}

void GlesState::Release_Samplers()
{
        for (std::map<SamplerKey, GLuint>::iterator it = Samplers.begin(); it != Samplers.end(); ++it) {
                GLuint name = it->second;
                // Forget first: a delete whose name is still in the cache could see it handed out again.
                for (unsigned unit = 0; unit < TEXTURE_UNITS; ++unit) {
                        if (SamplerUnitKnown[unit] && BoundSampler[unit] == name) {
                                SamplerUnitKnown[unit] = false;
                                BoundSamplerKeyKnown[unit] = false;
                        }
                }
                if (Api.DeleteSamplers != NULL) {
                        Api.DeleteSamplers(1, &name);
                }
        }
        Samplers.clear();
        SamplerStates.clear();
}

void GlesState::Clear_Sampler(GLint unit)
{
        if (unit < 0 || unit >= TEXTURE_UNITS) {
                if (Api.BindSampler != NULL) {
                        Api.BindSampler((GLuint)unit, 0);
                        ++Calls;
                        ++StateChanges;
                }
                return;
        }
        if (SamplerUnitKnown[unit] && BoundSampler[unit] == 0) {
                Note(false);
                return;
        }
        Api.BindSampler((GLuint)unit, 0);
        BoundSampler[unit] = 0;
        BoundSamplerKeyKnown[unit] = false;
        SamplerUnitKnown[unit] = true;
        Note(true);
}

void GlesState::Texture_Object_Parameters(GLuint name, GLint minFilter, GLint magFilter, GLint wrapS, GLint wrapT)
{
        if (name == 0) {
                return;
        }
        TextureEntry &entry = Textures[name];
        if (entry.Known && entry.MinFilter == minFilter && entry.MagFilter == magFilter && entry.WrapS == wrapS
                && entry.WrapT == wrapT) {
                Note(false);
                return;
        }
        BindTexture2D(0, name);
        if (!entry.Known || entry.MinFilter != minFilter) {
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter);
                entry.MinFilter = minFilter;
                ++Calls;
        }
        if (!entry.Known || entry.MagFilter != magFilter) {
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter);
                entry.MagFilter = magFilter;
                ++Calls;
        }
        if (!entry.Known || entry.WrapS != wrapS) {
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapS);
                entry.WrapS = wrapS;
                ++Calls;
        }
        if (!entry.Known || entry.WrapT != wrapT) {
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapT);
                entry.WrapT = wrapT;
                ++Calls;
        }
        entry.Known = true;
}

void GlesState::ForgetProgram(GLuint name)
{
        if (Known_Bit(KNOWN_PROGRAM) && Program == name) {
                Known &= ~(1u << KNOWN_PROGRAM);
        }
}

GLint Gles_Translate_Anisotropy(RenderUInt32 requested, bool supported)
{
        if (!supported || requested <= 1) {
                return 1;
        }
        if (requested > 16) {
                return 16;
        }
        return (GLint)requested;
}

GLfloat Gles_Translate_LodBias(RenderUInt32 bits)
{
        float value = 0.0f;
        memcpy(&value, &bits, sizeof(value));
        return value;
}

GLfloat Gles_Translate_Depth_Bias_Units(GLfloat bias, unsigned depthBits)
{
        if (bias == 0.0f) {
                return 0.0f;
        }
        if (depthBits != 16 && depthBits != 24) {
                depthBits = 24;
        }
        return bias * (GLfloat)(1u << depthBits);
}

bool Gles_Translate_BlendFactor(RenderUInt32 blend, GLenum &factor)
{
        switch (blend) {
        case D3DBLEND_ZERO: factor = GL_ZERO; return true;
        case D3DBLEND_ONE: factor = GL_ONE; return true;
        case D3DBLEND_SRCCOLOR: factor = GL_SRC_COLOR; return true;
        case D3DBLEND_INVSRCCOLOR: factor = GL_ONE_MINUS_SRC_COLOR; return true;
        case D3DBLEND_SRCALPHA: factor = GL_SRC_ALPHA; return true;
        case D3DBLEND_INVSRCALPHA: factor = GL_ONE_MINUS_SRC_ALPHA; return true;
        case D3DBLEND_DESTALPHA: factor = GL_DST_ALPHA; return true;
        case D3DBLEND_INVDESTALPHA: factor = GL_ONE_MINUS_DST_ALPHA; return true;
        case D3DBLEND_DESTCOLOR: factor = GL_DST_COLOR; return true;
        case D3DBLEND_INVDESTCOLOR: factor = GL_ONE_MINUS_DST_COLOR; return true;
        case D3DBLEND_SRCALPHASAT: factor = GL_SRC_ALPHA_SATURATE; return true;
        // D3DBLEND_BOTHSRCALPHA/BOTHINVSRCALPHA name a *pair* of factors, so they have no single
        // GLES factor; Gles_Translate_Blend_State resolves them.  Refusing them here keeps a caller
        // from silently getting half of the pair.
        case D3DBLEND_BOTHSRCALPHA:
        case D3DBLEND_BOTHINVSRCALPHA:
                return false;
        case D3DBLEND_BLENDFACTOR: factor = GL_CONSTANT_COLOR; return true;
        case D3DBLEND_INVBLENDFACTOR: factor = GL_ONE_MINUS_CONSTANT_COLOR; return true;
        default: return false;
        }
}

namespace {

/// Resolves one (source, destination) D3D9 blend pair.  A BOTH* value names both factors and the
/// other slot's state is not consulted; every other value names only the slot it is set in.
bool gles_blend_pair(RenderUInt32 sourceState, RenderUInt32 destinationState, GLenum &source,
        GLenum &destination)
{
        const bool sourceIsBoth = sourceState == D3DBLEND_BOTHSRCALPHA
                || sourceState == D3DBLEND_BOTHINVSRCALPHA;
        const bool destinationIsBoth = destinationState == D3DBLEND_BOTHSRCALPHA
                || destinationState == D3DBLEND_BOTHINVSRCALPHA;
        if (sourceIsBoth || destinationIsBoth) {
                const RenderUInt32 both = sourceIsBoth ? sourceState : destinationState;
                const bool sourceAlpha = both == D3DBLEND_BOTHSRCALPHA;
                source = sourceAlpha ? GL_SRC_ALPHA : GL_ONE_MINUS_SRC_ALPHA;
                destination = sourceAlpha ? GL_ONE_MINUS_SRC_ALPHA : GL_SRC_ALPHA;
                return true;
        }
        return Gles_Translate_BlendFactor(sourceState, source)
                && Gles_Translate_BlendFactor(destinationState, destination);
}

} // namespace

bool Gles_Translate_Blend_State(RenderUInt32 sourceState, RenderUInt32 destinationState,
        RenderUInt32 sourceAlphaState, RenderUInt32 destinationAlphaState,
        GLenum &source, GLenum &destination, GLenum &sourceAlpha, GLenum &destinationAlpha)
{
        return gles_blend_pair(sourceState, destinationState, source, destination)
                && gles_blend_pair(sourceAlphaState, destinationAlphaState, sourceAlpha, destinationAlpha);
}

bool Gles_Translate_BlendEquation(RenderUInt32 equation, GLenum &mode)
{
        switch (equation) {
        case D3DBLENDOP_ADD: mode = GL_FUNC_ADD; return true;
        case D3DBLENDOP_SUBTRACT: mode = GL_FUNC_SUBTRACT; return true;
        case D3DBLENDOP_REVSUBTRACT: mode = GL_FUNC_REVERSE_SUBTRACT; return true;
        case D3DBLENDOP_MIN: mode = GL_MIN; return true;
        case D3DBLENDOP_MAX: mode = GL_MAX; return true;
        default: return false;
        }
}

bool Gles_Translate_Cull(RenderUInt32 cull, bool reversed, bool &enabled, GLenum &frontFace,
        GLenum &cullFace)
{
        frontFace = reversed ? GL_CCW : GL_CW;
        switch (cull) {
        case D3DCULL_NONE:
                enabled = false;
                cullFace = GL_BACK;
                return true;
        case D3DCULL_CW:
                enabled = true;
                cullFace = GL_FRONT;
                return true;
        case D3DCULL_CCW:
                enabled = true;
                cullFace = GL_BACK;
                return true;
        default:
                enabled = false;
                cullFace = GL_BACK;
                return false;
        }
}

bool Gles_Translate_DepthFunction(RenderUInt32 compare, GLenum &function)
{
        switch (compare) {
        case D3DCMP_NEVER: function = GL_NEVER; return true;
        case D3DCMP_LESS: function = GL_LESS; return true;
        case D3DCMP_EQUAL: function = GL_EQUAL; return true;
        case D3DCMP_LESSEQUAL: function = GL_LEQUAL; return true;
        case D3DCMP_GREATER: function = GL_GREATER; return true;
        case D3DCMP_NOTEQUAL: function = GL_NOTEQUAL; return true;
        case D3DCMP_GREATEREQUAL: function = GL_GEQUAL; return true;
        case D3DCMP_ALWAYS: function = GL_ALWAYS; return true;
        default: return false;
        }
}

bool Gles_Translate_StencilOperation(RenderUInt32 operation, GLenum &op)
{
        switch (operation) {
        case D3DSTENCILOP_KEEP: op = GL_KEEP; return true;
        case D3DSTENCILOP_ZERO: op = GL_ZERO; return true;
        case D3DSTENCILOP_REPLACE: op = GL_REPLACE; return true;
        case D3DSTENCILOP_INCRSAT: op = GL_INCR; return true;
        case D3DSTENCILOP_DECRSAT: op = GL_DECR; return true;
        case D3DSTENCILOP_INVERT: op = GL_INVERT; return true;
        case D3DSTENCILOP_INCR: op = GL_INCR_WRAP; return true;
        case D3DSTENCILOP_DECR: op = GL_DECR_WRAP; return true;
        default: return false;
        }
}

bool Gles_Translate_AddressMode(RenderUInt32 address, GLenum &mode)
{
        switch (address) {
        case D3DTADDRESS_WRAP: mode = GL_REPEAT; return true;
        case D3DTADDRESS_MIRROR: mode = GL_MIRRORED_REPEAT; return true;
        case D3DTADDRESS_CLAMP: mode = GL_CLAMP_TO_EDGE; return true;
        default: return false;
        }
}

bool Gles_Translate_AddressMode(RenderUInt32 address, bool borderClampSupported, GLenum &mode)
{
        if (address == D3DTADDRESS_BORDER && borderClampSupported) {
                mode = GL_CLAMP_TO_BORDER_EXT;
                return true;
        }
        return Gles_Translate_AddressMode(address, mode);
}

void Gles_Translate_Border_Colour(RenderUInt32 colour, GLfloat out[4])
{
        out[0] = (GLfloat)((colour >> 16) & 0xFF) / 255.0f;
        out[1] = (GLfloat)((colour >> 8) & 0xFF) / 255.0f;
        out[2] = (GLfloat)(colour & 0xFF) / 255.0f;
        out[3] = (GLfloat)((colour >> 24) & 0xFF) / 255.0f;
}

bool Gles_Translate_TextureFilter(RenderUInt32 filter, bool mip, GLenum &mode)
{
        switch (filter) {
        case D3DTEXF_POINT: mode = mip ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST; return true;
        case D3DTEXF_LINEAR: mode = mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR; return true;
        case D3DTEXF_ANISOTROPIC: mode = mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR; return true;
        default: return false;
        }
}

bool Gles_Translate_MinFilter(RenderUInt32 minFilter, RenderUInt32 mipFilter, GLenum &mode)
{
        if (mipFilter == D3DTEXF_NONE) {
                // D3D9's MIPFILTER_NONE is the non-mipmapped minification filter, not "leave the
                // minification mode alone": GLES spells it without a MIPMAP suffix.
                return Gles_Translate_TextureFilter(minFilter, false, mode);
        }
        if (mipFilter != D3DTEXF_POINT && mipFilter != D3DTEXF_LINEAR && mipFilter != D3DTEXF_ANISOTROPIC) {
                return false;
        }
        const bool linearMip = mipFilter == D3DTEXF_LINEAR || mipFilter == D3DTEXF_ANISOTROPIC;
        switch (minFilter) {
        case D3DTEXF_POINT:
                mode = linearMip ? GL_NEAREST_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST;
                return true;
        case D3DTEXF_LINEAR:
        case D3DTEXF_ANISOTROPIC:
                mode = linearMip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST;
                return true;
        default:
                return false;
        }
}

bool Gles_Translate_DepthTest(RenderUInt32 value, bool &enabled)
{
        switch (value) {
        case D3DZB_FALSE: enabled = false; return true;
        case D3DZB_TRUE: enabled = true; return true;
        default: return false;
        }
}

bool Gles_Depth_Format_Bits(RenderUInt32 format, unsigned &depthBits, bool &stencil)
{
        depthBits = 0;
        stencil = false;
        switch (format) {
        case D3DFMT_D16:
        case D3DFMT_D16_LOCKABLE:
                depthBits = 16;
                return true;
        case D3DFMT_D24X8:
                depthBits = 24;
                return true;
        case D3DFMT_D24S8:
                depthBits = 24;
                stencil = true;
                return true;
        default:
                return false;
        }
}
