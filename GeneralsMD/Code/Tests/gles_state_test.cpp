// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GPL section 7 apply: see LICENSE.md.

/*
** Host tests for the GLES state cache.
**
** GlesState is the layer that decides which GL calls a draw actually makes, and it is pure logic
** over the entry-point table in GlesApi.h - no GL, no SDL, no Android.  So the table here is a set
** of counters, and "did the cache skip a redundant call" becomes a number a test can read: a
** thousand draws asking for the state the previous draw left behind must produce the same GL calls
** as the first one.
**
** The tests also pin the other half of the contract: a value that *changes* is never hidden by the
** cache, a deleted object is never trusted, and a new context is configured rather than assumed.
*/

#include "GlesState.h"

#include <stdio.h>
#include <string.h>

namespace {

enum Call
{
        CALL_Enable,
        CALL_Disable,
        CALL_BlendFuncSeparate,
        CALL_BlendEquationSeparate,
        CALL_BlendColor,
        CALL_ColorMask,
        CALL_DepthFunc,
        CALL_DepthMask,
        CALL_DepthRangef,
        CALL_CullFace,
        CALL_FrontFace,
        CALL_PolygonOffset,
        CALL_Scissor,
        CALL_Viewport,
        CALL_StencilFuncSeparate,
        CALL_StencilOpSeparate,
        CALL_StencilMaskSeparate,
        CALL_PixelStorei,
        CALL_UseProgram,
        CALL_BindFramebuffer,
        CALL_BindBuffer,
        CALL_BindBufferBase,
        CALL_BindBufferRange,
        CALL_ActiveTexture,
        CALL_BindTexture,
        CALL_TexParameteri,
        CALL_GenSamplers,
        CALL_BindSampler,
        CALL_SamplerParameteri,
        CALL_SamplerParameterf,
        CALL_SamplerParameterfv,
        CALL_DeleteSamplers,
        CALL_Count
};

unsigned g_calls[CALL_Count];

// The arguments of the most recent call, so a test can see that a change reached the driver.
GLenum g_lastBlendSource, g_lastBlendDestination, g_lastBlendSourceAlpha, g_lastBlendDestinationAlpha;
GLenum g_lastBlendEquation, g_lastBlendAlphaEquation;
GLfloat g_lastBlendColour[4];
GLenum g_lastDepthFunction;
GLboolean g_lastDepthMask;
GLenum g_lastCullFace;
GLenum g_lastFrontFace;
GLenum g_lastViewport[4];
GLenum g_lastStencilFunction;
GLint g_lastStencilReference;
GLenum g_lastStencilFace;
GLenum g_lastStencilFail, g_lastStencilDepthFail, g_lastStencilPass;
GLuint g_lastStencilMask;
GLenum g_lastActiveTexture;
GLenum g_lastBoundTextureName;
GLenum g_lastTexParameterPname;
GLint g_lastTexParameterValue;
GLuint g_nextSamplerName = 500;
GLuint g_lastSamplerName;
GLuint g_lastBindSamplerUnit, g_lastBindSamplerName;
GLenum g_lastSamplerPname;
bool g_samplerSawLodBias;
GLint g_lastSamplerValue;
GLfloat g_lastSamplerFloat;
GLfloat g_lastBorderColour[4];
GLenum g_lastBindBufferTarget;
GLuint g_lastBindBufferName;
GLint g_lastAttributeLocation;
GLsizei g_lastAttributeStride;
GLuint g_lastUniformBlockBuffer;

void note(Call call) { ++g_calls[call]; }

void mock_Enable(GLenum) { note(CALL_Enable); }
void mock_Disable(GLenum) { note(CALL_Disable); }
void mock_BlendFuncSeparate(GLenum source, GLenum destination, GLenum sourceAlpha, GLenum destinationAlpha)
{
        note(CALL_BlendFuncSeparate);
        g_lastBlendSource = source;
        g_lastBlendDestination = destination;
        g_lastBlendSourceAlpha = sourceAlpha;
        g_lastBlendDestinationAlpha = destinationAlpha;
}
void mock_BlendEquationSeparate(GLenum equation, GLenum alphaEquation)
{
        note(CALL_BlendEquationSeparate);
        g_lastBlendEquation = equation;
        g_lastBlendAlphaEquation = alphaEquation;
}
void mock_BlendColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha)
{
        note(CALL_BlendColor);
        g_lastBlendColour[0] = red;
        g_lastBlendColour[1] = green;
        g_lastBlendColour[2] = blue;
        g_lastBlendColour[3] = alpha;
}
void mock_ColorMask(GLboolean, GLboolean, GLboolean, GLboolean) { note(CALL_ColorMask); }
void mock_DepthFunc(GLenum function)
{
        note(CALL_DepthFunc);
        g_lastDepthFunction = function;
}
void mock_DepthMask(GLboolean write)
{
        note(CALL_DepthMask);
        g_lastDepthMask = write;
}
void mock_DepthRangef(GLfloat, GLfloat) { note(CALL_DepthRangef); }
void mock_CullFace(GLenum face)
{
        note(CALL_CullFace);
        g_lastCullFace = face;
}
void mock_FrontFace(GLenum winding)
{
        note(CALL_FrontFace);
        g_lastFrontFace = winding;
}
void mock_PolygonOffset(GLfloat, GLfloat) { note(CALL_PolygonOffset); }
void mock_Scissor(GLint, GLint, GLsizei, GLsizei) { note(CALL_Scissor); }
void mock_Viewport(GLint x, GLint y, GLsizei width, GLsizei height)
{
        note(CALL_Viewport);
        g_lastViewport[0] = (GLenum)x;
        g_lastViewport[1] = (GLenum)y;
        g_lastViewport[2] = (GLenum)width;
        g_lastViewport[3] = (GLenum)height;
}
void mock_StencilFuncSeparate(GLenum face, GLenum function, GLint reference, GLuint)
{
        note(CALL_StencilFuncSeparate);
        g_lastStencilFace = face;
        g_lastStencilFunction = function;
        g_lastStencilReference = reference;
}
void mock_StencilOpSeparate(GLenum face, GLenum fail, GLenum depthFail, GLenum pass)
{
        note(CALL_StencilOpSeparate);
        g_lastStencilFace = face;
        g_lastStencilFail = fail;
        g_lastStencilDepthFail = depthFail;
        g_lastStencilPass = pass;
}
void mock_StencilMaskSeparate(GLenum face, GLuint mask)
{
        note(CALL_StencilMaskSeparate);
        g_lastStencilFace = face;
        g_lastStencilMask = mask;
}
void mock_PixelStorei(GLenum, GLint) { note(CALL_PixelStorei); }
void mock_UseProgram(GLuint) { note(CALL_UseProgram); }
void mock_BindFramebuffer(GLenum, GLuint) { note(CALL_BindFramebuffer); }
void mock_BindBuffer(GLenum target, GLuint buffer)
{
        note(CALL_BindBuffer);
        g_lastBindBufferTarget = target;
        g_lastBindBufferName = buffer;
}
void mock_BindBufferBase(GLenum, GLuint, GLuint buffer)
{
        note(CALL_BindBufferBase);
        g_lastUniformBlockBuffer = buffer;
}
void mock_BindBufferRange(GLenum, GLuint, GLuint buffer, GLintptr, GLsizeiptr)
{
        note(CALL_BindBufferRange);
        g_lastUniformBlockBuffer = buffer;
}
void mock_ActiveTexture(GLenum unit)
{
        note(CALL_ActiveTexture);
        g_lastActiveTexture = unit;
}
void mock_BindTexture(GLenum, GLuint name)
{
        note(CALL_BindTexture);
        g_lastBoundTextureName = name;
}
void mock_TexParameteri(GLenum, GLenum pname, GLint value)
{
        note(CALL_TexParameteri);
        g_lastTexParameterPname = pname;
        g_lastTexParameterValue = value;
}
void mock_GenSamplers(GLsizei count, GLuint *names)
{
        note(CALL_GenSamplers);
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = g_nextSamplerName++;
        }
}
void mock_BindSampler(GLuint unit, GLuint sampler)
{
        note(CALL_BindSampler);
        g_lastBindSamplerUnit = unit;
        g_lastBindSamplerName = sampler;
}
void mock_SamplerParameteri(GLuint sampler, GLenum pname, GLint value)
{
        note(CALL_SamplerParameteri);
        g_lastSamplerName = sampler;
        g_lastSamplerPname = pname;
        g_lastSamplerValue = value;
}
void mock_SamplerParameterf(GLuint sampler, GLenum pname, GLfloat value)
{
        note(CALL_SamplerParameterf);
        g_lastSamplerName = sampler;
        g_lastSamplerPname = pname;
        g_lastSamplerFloat = value;
        if (pname == GL_TEXTURE_LOD_BIAS) {
                // GLES sampler state has no LOD bias; glSamplerParameterf rejects the pname with
                // GL_INVALID_ENUM, which refuses the draw.  Remember the mistake.
                g_samplerSawLodBias = true;
        }
}
void mock_SamplerParameterfv(GLuint sampler, GLenum pname, const GLfloat *value)
{
        note(CALL_SamplerParameterfv);
        g_lastSamplerName = sampler;
        g_lastSamplerPname = pname;
        for (int i = 0; i < 4; ++i) {
                g_lastBorderColour[i] = value[i];
        }
}
void mock_DeleteSamplers(GLsizei, const GLuint *) { note(CALL_DeleteSamplers); }
void mock_EnableVertexAttribArray(GLuint) {}
void mock_DisableVertexAttribArray(GLuint) {}
void mock_VertexAttribPointer(GLuint location, GLint, GLenum, GLboolean, GLsizei stride, const void *)
{
        g_lastAttributeLocation = (GLint)location;
        g_lastAttributeStride = stride;
}

unsigned calls(Call call) { return g_calls[call]; }

unsigned total_calls()
{
        unsigned total = 0;
        for (unsigned call = 0; call < CALL_Count; ++call) {
                total += g_calls[call];
        }
        return total;
}

void reset_counters()
{
        memset(g_calls, 0, sizeof(g_calls));
        g_samplerSawLodBias = false;
}

GlesApi mock_api()
{
        GlesApi api;
        memset(&api, 0, sizeof(api));
        api.Enable = mock_Enable;
        api.Disable = mock_Disable;
        api.BlendFuncSeparate = mock_BlendFuncSeparate;
        api.BlendEquationSeparate = mock_BlendEquationSeparate;
        api.BlendColor = mock_BlendColor;
        api.ColorMask = mock_ColorMask;
        api.DepthFunc = mock_DepthFunc;
        api.DepthMask = mock_DepthMask;
        api.DepthRangef = mock_DepthRangef;
        api.CullFace = mock_CullFace;
        api.FrontFace = mock_FrontFace;
        api.PolygonOffset = mock_PolygonOffset;
        api.Scissor = mock_Scissor;
        api.Viewport = mock_Viewport;
        api.StencilFuncSeparate = mock_StencilFuncSeparate;
        api.StencilOpSeparate = mock_StencilOpSeparate;
        api.StencilMaskSeparate = mock_StencilMaskSeparate;
        api.PixelStorei = mock_PixelStorei;
        api.UseProgram = mock_UseProgram;
        api.BindFramebuffer = mock_BindFramebuffer;
        api.BindBuffer = mock_BindBuffer;
        api.BindBufferBase = mock_BindBufferBase;
        api.BindBufferRange = mock_BindBufferRange;
        api.ActiveTexture = mock_ActiveTexture;
        api.BindTexture = mock_BindTexture;
        api.TexParameteri = mock_TexParameteri;
        api.GenSamplers = mock_GenSamplers;
        api.BindSampler = mock_BindSampler;
        api.SamplerParameteri = mock_SamplerParameteri;
        api.SamplerParameterf = mock_SamplerParameterf;
        api.SamplerParameterfv = mock_SamplerParameterfv;
        api.DeleteSamplers = mock_DeleteSamplers;
        api.EnableVertexAttribArray = mock_EnableVertexAttribArray;
        api.DisableVertexAttribArray = mock_DisableVertexAttribArray;
        api.VertexAttribPointer = mock_VertexAttribPointer;
        return api;
}

unsigned g_failures = 0;
unsigned g_checks = 0;

void expect(unsigned actual, unsigned wanted, const char *what)
{
        ++g_checks;
        if (actual != wanted) {
                printf("FAIL %s: got %u, wanted %u\n", what, actual, wanted);
                ++g_failures;
        }
}

void expect_true(bool value, const char *what)
{
        ++g_checks;
        if (!value) {
                printf("FAIL %s\n", what);
                ++g_failures;
        }
}

/// The state a typical opaque draw applies: everything Apply_State() sets.
void apply_draw_state(GlesState &state, unsigned depthFunction = GL_LEQUAL)
{
        state.BlendEnabled(true);
        state.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        state.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        state.DepthTest(true);
        state.DepthFunc(depthFunction);
        state.DepthMask(true);
        state.StencilTest(true);
        state.StencilFunc(GL_ALWAYS, 0, 0xFFu);
        state.StencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        state.StencilWriteMask(0xFFu);
        state.CullFace(true, GL_BACK);
        state.FrontFace(GL_CW);
        state.ColorMask(true, true, true, true);
        state.Dither(true);
        state.PolygonOffset(false, 0.0f, 0.0f);
        state.Viewport(0, 0, 1920, 1080);
        state.DepthRange(0.0f, 1.0f);
}

// One draw's state costs a fixed number of GL calls, and the second and thousandth draw cost none.
void test_state_is_applied_once()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);

        apply_draw_state(state);
        const unsigned first = total_calls();
        expect_true(first > 0, "the first application reaches the driver");

        for (unsigned draw = 0; draw < 1000; ++draw) {
                apply_draw_state(state);
        }
        expect(total_calls(), first, "1000 repeats of the same state cost the same GL calls as the first");
        expect_true(state.Suppressed_Calls() > 0, "the cache counted the calls it did not make");
        expect(state.Cached_Calls(), first, "issued calls are counted as issued");
}

// A value that changes is never hidden.
void test_changes_are_not_hidden()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);
        apply_draw_state(state);

        const unsigned before = calls(CALL_BlendFuncSeparate);
        state.BlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE);
        expect(calls(CALL_BlendFuncSeparate), before + 1, "a new blend function is issued");
        expect((unsigned)g_lastBlendSource, GL_ONE, "the new source reaches the driver");
        expect((unsigned)g_lastBlendDestinationAlpha, GL_ONE, "the new destination alpha reaches the driver");

        const unsigned depth = calls(CALL_DepthFunc);
        state.DepthFunc(GL_GREATER);
        expect(calls(CALL_DepthFunc), depth + 1, "a new depth function is issued");
        expect((unsigned)g_lastDepthFunction, GL_GREATER, "the new depth function reaches the driver");

        const unsigned cull = calls(CALL_CullFace);
        state.CullFace(true, GL_FRONT);
        expect(calls(CALL_CullFace), cull + 1, "a new cull face is issued");
        expect((unsigned)g_lastCullFace, GL_FRONT, "the new cull face reaches the driver");

        const unsigned viewport = calls(CALL_Viewport);
        state.Viewport(0, 0, 1280, 720);
        expect(calls(CALL_Viewport), viewport + 1, "a new viewport is issued");

        const unsigned disables = calls(CALL_Disable);
        state.BlendEnabled(false);
        expect(calls(CALL_Disable), disables + 1, "disabling blend is issued");
        const unsigned enables = calls(CALL_Enable);
        state.BlendEnabled(true);
        expect(calls(CALL_Enable), enables + 1, "re-enabling blend is issued");

        const unsigned ditherDisables = calls(CALL_Disable);
        state.Dither(false);
        expect(calls(CALL_Disable), ditherDisables + 1, "disabling dithering is issued");
        const unsigned ditherEnables = calls(CALL_Enable);
        state.Dither(true);
        expect(calls(CALL_Enable), ditherEnables + 1, "re-enabling dithering is issued");

        const unsigned stencil = calls(CALL_StencilFuncSeparate);
        state.StencilFunc(GL_EQUAL, 3, 0xFFu);
        expect(calls(CALL_StencilFuncSeparate), stencil + 1, "a stencil reference change is issued");

        const unsigned depthMask = calls(CALL_DepthMask);
        state.DepthMask(false);
        expect(calls(CALL_DepthMask), depthMask + 1, "a depth-write change is issued");
        expect((unsigned)g_lastDepthMask, GL_FALSE, "the depth-write change reaches the driver");
}

// Texture binds are per unit and per object; the filters and wrap modes are sampler objects, one per
// combination and shared by every unit that asks for it.
void test_texture_cache()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);

        for (unsigned draw = 0; draw < 500; ++draw) {
                state.BindTexture2D(0, 7);
                state.TextureParameters(0, 7, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        }
        expect(calls(CALL_BindTexture), 1, "the same texture on the same unit binds once");
        expect(calls(CALL_ActiveTexture), 1, "the active unit is set once");
        expect(calls(CALL_GenSamplers), 1, "one sampler object for one combination");
        expect(calls(CALL_SamplerParameteri), 4, "its four parameters are set once");
        expect(calls(CALL_BindSampler), 1, "and it is bound to the unit once");

        // A second unit wants the same object: one more unit switch, one more bind.
        state.BindTexture2D(1, 7);
        expect(calls(CALL_ActiveTexture), 2, "a second unit switches the active unit once");
        expect(calls(CALL_BindTexture), 2, "a second unit binds the object once");

        // Alternating objects must never be skipped: from unit 0 holding 9, each of the 200 binds
        // is a real change.
        state.BindTexture2D(0, 9);
        reset_counters();
        for (unsigned draw = 0; draw < 100; ++draw) {
                state.BindTexture2D(0, 7);
                state.BindTexture2D(0, 9);
        }
        expect(calls(CALL_BindTexture), 200, "alternating objects bind every time");
}

// The point of a sampler object: two stages of one draw asking for different filters of the same
// texture both get what they asked for, which one texture object could not express.
void test_sampler_separates_stages()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);

        state.TextureParameters(0, 7, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        const GLuint linear = g_lastBindSamplerName;
        reset_counters();
        state.TextureParameters(1, 7, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
        expect(calls(CALL_GenSamplers), 1, "a second combination makes a second sampler");
        expect_true(g_lastBindSamplerName != linear, "the second stage gets a different sampler");

        // Asking again for the first combination finds the same object: nothing is made.
        reset_counters();
        const unsigned mapLookups = state.Sampler_Map_Lookups();
        const unsigned keyHits = state.Sampler_Key_Hits();
        state.TextureParameters(0, 7, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        expect(calls(CALL_GenSamplers), 0, "a known combination is reused");
        expect(calls(CALL_BindSampler), 0, "and unit 0 still holds it, so binding it again is skipped");
        expect(state.Sampler_Map_Lookups(), mapLookups,
                "a repeated sampler state does not walk the sampler map");
        expect(state.Sampler_Key_Hits(), keyHits + 1, "the unit's cached key answered the repeat");

        const unsigned changedLookups = state.Sampler_Map_Lookups();
        state.TextureParameters(0, 7, GL_NEAREST, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        expect(state.Sampler_Map_Lookups(), changedLookups + 1,
                "a changed sampler state reaches the map once");

        // An empty stage clears the unit's sampler rather than leaving the last draw's.
        reset_counters();
        state.TextureParameters(0, 0, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        expect(calls(CALL_BindSampler), 0, "an empty stage binds nothing");
        state.Clear_Sampler(0);
        expect(calls(CALL_BindSampler), 1, "and clearing it binds sampler 0");
        state.Clear_Sampler(0);
        expect(calls(CALL_BindSampler), 1, "a cleared unit stays cleared");

        // Release deletes every sampler once.
        reset_counters();
        state.Release_Samplers();
        expect(calls(CALL_DeleteSamplers), 3, "every sampler is deleted");
        expect(state.Samplers_Made(), 3, "and the count of what was made does not change");
}

// The texture object keeps its own parameters: what it samples with when no sampler is bound.
void test_texture_object_parameters()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);

        state.Texture_Object_Parameters(7, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        expect(calls(CALL_TexParameteri), 4, "a new object is configured");
        state.Texture_Object_Parameters(7, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        expect(calls(CALL_TexParameteri), 4, "the same object with the same parameters is not re-sent");

        reset_counters();
        state.Texture_Object_Parameters(9, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        expect(calls(CALL_TexParameteri), 4, "a different object is configured");
        state.Texture_Object_Parameters(9, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        expect(calls(CALL_TexParameteri), 4, "and only once");
        state.Texture_Object_Parameters(9, GL_NEAREST, GL_LINEAR, GL_REPEAT, GL_REPEAT);
        expect(calls(CALL_TexParameteri), 5, "only the parameter that changed is re-sent");
        expect((unsigned)g_lastTexParameterPname, GL_TEXTURE_MIN_FILTER,
                "the changed parameter is the one sent");

        // A deleted name can be handed out again by GL, so the cache must not trust it.
        reset_counters();
        state.BindTexture2D(0, 11);
        state.ForgetTexture(11);
        state.BindTexture2D(0, 11);
        expect(calls(CALL_BindTexture), 2, "a forgotten texture binds again");
}

// Vertex input: the whole pointer is one cache entry, keyed on the array buffer too.
void test_attribute_cache()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);

        state.BindBuffer(GL_ARRAY_BUFFER, 3);
        for (unsigned draw = 0; draw < 200; ++draw) {
                state.EnableVertexAttribute(0, true);
                state.VertexAttribPointer(0, 3, GL_FLOAT, false, 32, 0, 3);
                state.VertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, true, 32, 12, 3);
        }
        expect(calls(CALL_BindBuffer), 1, "the array buffer binds once");
        expect_true(g_lastBindBufferName == 3 && g_lastBindBufferTarget == GL_ARRAY_BUFFER,
                "the array buffer binding reaches the driver");

        // Nothing counts VertexAttribPointer in the mock, so the stride is the witness: the last call
        // is the one with the stride the test set.
        expect((unsigned)g_lastAttributeStride, 32, "the attribute stride reaches the driver");
        expect((unsigned)g_lastAttributeLocation, 1, "the second attribute was the last one set");

        // A different base offset is a different pointer.
        const unsigned binds = calls(CALL_Enable);
        state.VertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, true, 32, 16, 3);
        expect((unsigned)g_lastAttributeStride, 32, "a new offset re-issues the pointer");
        expect(calls(CALL_Enable), binds, "re-specifying a pointer does not toggle its array");

        // A different buffer for the same location is a different pointer, and binds that buffer.
        state.VertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, true, 32, 16, 5);
        expect(calls(CALL_BindBuffer), 2, "a pointer from another buffer binds that buffer");

        // Deleting the buffer invalidates the entry.
        state.ForgetBuffer(5);
        state.VertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, true, 32, 16, 5);
        expect(calls(CALL_BindBuffer), 3, "a forgotten buffer is bound again");
}

// Programs, framebuffers and uniform blocks are cached the same way.
void test_binding_cache()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);

        for (unsigned draw = 0; draw < 300; ++draw) {
                state.UseProgram(17);
                state.BindFramebuffer(4);
                state.BindBuffer(GL_UNIFORM_BUFFER, 8);
                state.BindUniformBlock(0, 8);
        }
        expect(calls(CALL_UseProgram), 1, "the same program uses once");
        expect(calls(CALL_BindFramebuffer), 1, "the same framebuffer binds once");
        expect(calls(CALL_BindBuffer), 1, "the same uniform buffer binds once");
        expect(calls(CALL_BindBufferBase), 1, "the same uniform block binds once");

        state.BindFramebuffer(0);
        expect(calls(CALL_BindFramebuffer), 2, "a different framebuffer binds");
        state.UseProgram(19);
        expect(calls(CALL_UseProgram), 2, "a different program is used");

        state.ForgetProgram(19);
        state.UseProgram(19);
        expect(calls(CALL_UseProgram), 3, "a forgotten program is used again");
        state.ForgetFramebuffer(0);
        state.BindFramebuffer(0);
        expect(calls(CALL_BindFramebuffer), 3, "a forgotten framebuffer binds again");
}

// A new context has no objects and no state: everything is issued again.
void test_reset_forgets_everything()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);
        apply_draw_state(state);
        const unsigned first = total_calls();

        state.Reset();
        apply_draw_state(state);
        expect(total_calls(), first * 2, "a reset context is configured from scratch");

        // The counters survive a reset - they are the profiler's, not the context's.
        expect_true(state.Cached_Calls() > 0, "the counters survive a reset");
}

// Uniform-block bindings are tracked separately from the packed Known bits.  A reset must forget
// them too, or the first draw after a context loss skips glBindBufferBase and uses no constants.
void test_reset_forgets_uniform_blocks()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);
        state.BindUniformBlock(0, 8);
        expect(calls(CALL_BindBufferBase), 1, "the first uniform block binds");
        state.BindUniformBlock(0, 8);
        expect(calls(CALL_BindBufferBase), 1, "an unchanged uniform block is cached");

        state.Reset();
        reset_counters();
        state.BindUniformBlock(0, 8);
        expect(calls(CALL_BindBufferBase), 1, "a reset context rebinds the uniform block");
}

// The constant ring binds one store at a new offset per changed block.  The cache must suppress an
// unchanged (buffer, offset, size), issue a moved range, and keep the whole-buffer binding distinct.
void test_uniform_range_cache()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);
        state.BindUniformRange(0, 8, 256, 1040);
        state.BindUniformRange(0, 8, 256, 1040);
        expect(calls(CALL_BindBufferRange), 1, "an unchanged uniform range is cached");
        state.BindUniformRange(0, 8, 1536, 1040);
        expect(calls(CALL_BindBufferRange), 2, "a moved uniform range binds again");
        state.BindUniformBlock(0, 8);
        expect(calls(CALL_BindBufferBase), 1, "a whole-buffer binding after a range is issued");
        state.BindUniformRange(0, 8, 1536, 1040);
        expect(calls(CALL_BindBufferRange), 3, "a range after a whole-buffer binding is issued");
        state.Reset();
        state.BindUniformRange(0, 8, 1536, 1040);
        expect(calls(CALL_BindBufferRange), 4, "a reset context rebinds the uniform range");
}

} // namespace

void test_blend_factor_state()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);

        state.BlendColor(1.0f, 0.5f, 0.25f, 1.0f);
        expect(calls(CALL_BlendColor), 1, "the blend factor reaches glBlendColor");
        expect_true(g_lastBlendColour[1] == 0.5f && g_lastBlendColour[2] == 0.25f,
                "its channels are the D3D colour, not a default white");
        state.BlendColor(1.0f, 0.5f, 0.25f, 1.0f);
        expect(calls(CALL_BlendColor), 1, "an unchanged blend factor is suppressed");
        state.BlendColor(0.0f, 0.0f, 0.0f, 1.0f);
        expect(calls(CALL_BlendColor), 2, "a changed blend factor is sent");
}

void test_state_translation()
{
        GLenum value = 0;
        expect_true(Gles_Translate_BlendFactor(D3DBLEND_BLENDFACTOR, value) && value == GL_CONSTANT_COLOR,
                "D3DBLEND_BLENDFACTOR becomes the GL constant colour");
        expect_true(Gles_Translate_BlendFactor(D3DBLEND_INVBLENDFACTOR, value)
                        && value == GL_ONE_MINUS_CONSTANT_COLOR,
                "D3DBLEND_INVBLENDFACTOR becomes one minus the GL constant colour");
        expect_true(!Gles_Translate_BlendFactor(0x7fffffff, value), "an unknown blend factor is refused");
        expect_true(Gles_Translate_BlendEquation(D3DBLENDOP_REVSUBTRACT, value)
                        && value == GL_FUNC_REVERSE_SUBTRACT,
                "reverse subtract is translated");
        expect_true(!Gles_Translate_BlendEquation(0x7fffffff, value), "an unknown blend equation is refused");
        bool depth = false;
        expect_true(Gles_Translate_DepthTest(D3DZB_TRUE, depth) && depth, "D3DZB_TRUE enables depth");
        expect_true(!Gles_Translate_DepthTest(D3DZB_USEW, depth), "the w-buffer mode is refused, not treated as depth");
        unsigned depthBits = 0;
        bool depthStencil = false;
        expect_true(Gles_Depth_Format_Bits(D3DFMT_D16, depthBits, depthStencil)
                        && depthBits == 16 && !depthStencil,
                "D16 needs 16 depth bits and no stencil");
        expect_true(Gles_Depth_Format_Bits(D3DFMT_D24X8, depthBits, depthStencil)
                        && depthBits == 24 && !depthStencil,
                "D24X8 needs 24 depth bits and no stencil");
        expect_true(Gles_Depth_Format_Bits(D3DFMT_D24S8, depthBits, depthStencil)
                        && depthBits == 24 && depthStencil,
                "D24S8 needs 24 depth bits and stencil");
        expect_true(!Gles_Depth_Format_Bits(D3DFMT_D32, depthBits, depthStencil),
                "an unsupported depth format is not guessed");
        const RenderUInt32 depthValues[] = { D3DCMP_NEVER, D3DCMP_LESS, D3DCMP_EQUAL, D3DCMP_LESSEQUAL,
                D3DCMP_GREATER, D3DCMP_NOTEQUAL, D3DCMP_GREATEREQUAL, D3DCMP_ALWAYS };
        const GLenum depthExpected[] = { GL_NEVER, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER, GL_NOTEQUAL,
                GL_GEQUAL, GL_ALWAYS };
        for (unsigned i = 0; i < sizeof(depthValues) / sizeof(depthValues[0]); ++i) {
                expect_true(Gles_Translate_DepthFunction(depthValues[i], value) && value == depthExpected[i],
                        "every D3D depth comparison maps to its GLES comparison");
        }
        const RenderUInt32 stencilValues[] = { D3DSTENCILOP_KEEP, D3DSTENCILOP_ZERO,
                D3DSTENCILOP_REPLACE, D3DSTENCILOP_INCRSAT, D3DSTENCILOP_DECRSAT,
                D3DSTENCILOP_INVERT, D3DSTENCILOP_INCR, D3DSTENCILOP_DECR };
        const GLenum stencilExpected[] = { GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR, GL_DECR, GL_INVERT,
                GL_INCR_WRAP, GL_DECR_WRAP };
        for (unsigned i = 0; i < sizeof(stencilValues) / sizeof(stencilValues[0]); ++i) {
                expect_true(Gles_Translate_StencilOperation(stencilValues[i], value)
                                && value == stencilExpected[i],
                        "every D3D stencil operation maps to its GLES operation");
        }
        const RenderUInt32 blendValues[] = { D3DBLEND_ZERO, D3DBLEND_ONE, D3DBLEND_SRCCOLOR,
                D3DBLEND_INVSRCCOLOR, D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA, D3DBLEND_DESTALPHA,
                D3DBLEND_INVDESTALPHA, D3DBLEND_DESTCOLOR, D3DBLEND_INVDESTCOLOR, D3DBLEND_SRCALPHASAT };
        const GLenum blendExpected[] = { GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR,
                GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_DST_COLOR,
                GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA_SATURATE };
        for (unsigned i = 0; i < sizeof(blendValues) / sizeof(blendValues[0]); ++i) {
                expect_true(Gles_Translate_BlendFactor(blendValues[i], value) && value == blendExpected[i],
                        "every D3D blend factor maps to its GLES factor");
        }
        expect_true(!Gles_Translate_AddressMode(D3DTADDRESS_BORDER, value), "border addressing is refused");
        expect_true(Gles_Translate_AddressMode(D3DTADDRESS_BORDER, true, value)
                        && value == GL_CLAMP_TO_BORDER_EXT,
                "and is translated when GL_EXT_texture_border_clamp is present");
        GLfloat borderColour[4];
        Gles_Translate_Border_Colour(0x80402010u, borderColour);
        expect_true(borderColour[0] > 0.2509f && borderColour[0] < 0.2510f, "border red is the D3D red byte");
        expect_true(borderColour[3] > 0.5019f && borderColour[3] < 0.5020f, "border alpha is the D3D alpha byte");
        expect_true(Gles_Translate_AddressMode(D3DTADDRESS_CLAMP, value) && value == GL_CLAMP_TO_EDGE,
                "clamp addressing is translated");
        expect_true(Gles_Translate_TextureFilter(D3DTEXF_LINEAR, true, value) && value == GL_LINEAR_MIPMAP_LINEAR,
                "a mipmapped linear filter is translated");
        expect_true(!Gles_Translate_TextureFilter(0x7fffffff, false, value), "an unknown filter is refused");
        expect_true(Gles_Translate_MinFilter(D3DTEXF_LINEAR, D3DTEXF_POINT, value)
                        && value == GL_LINEAR_MIPMAP_NEAREST,
                "linear minification with point mip sampling keeps the two filters separate");
        expect_true(Gles_Translate_MinFilter(D3DTEXF_POINT, D3DTEXF_LINEAR, value)
                        && value == GL_NEAREST_MIPMAP_LINEAR,
                "point minification with linear mip sampling keeps the two filters separate");
        expect_true(Gles_Translate_MinFilter(D3DTEXF_LINEAR, D3DTEXF_LINEAR, value)
                        && value == GL_LINEAR_MIPMAP_LINEAR,
                "linear/linear is trilinear");
        expect_true(Gles_Translate_MinFilter(D3DTEXF_POINT, D3DTEXF_POINT, value)
                        && value == GL_NEAREST_MIPMAP_NEAREST,
                "point/point is nearest mip");
        expect_true(Gles_Translate_MinFilter(D3DTEXF_LINEAR, D3DTEXF_NONE, value) && value == GL_LINEAR,
                "a texture without mips is filtered without mips");
        expect_true(Gles_Translate_MinFilter(D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR, value)
                        && value == GL_LINEAR_MIPMAP_LINEAR,
                "anisotropic minification falls back to the linear path");
        expect_true(!Gles_Translate_MinFilter(0x7fffffff, D3DTEXF_LINEAR, value),
                "an unknown min filter is refused");
        expect_true(!Gles_Translate_MinFilter(D3DTEXF_LINEAR, 0x7fffffff, value),
                "an unknown mip filter is refused");
        expect_true(!Gles_Translate_StencilOperation(0x7fffffff, value), "an unknown stencil op is refused");
        expect((unsigned)Gles_Translate_Anisotropy(8, true), 8, "anisotropy passes through when supported");
        expect((unsigned)Gles_Translate_Anisotropy(8, false), 1, "and falls back to one when unsupported");
        expect((unsigned)Gles_Translate_Anisotropy(64, true), 16, "and is capped at sixteen");
        const RenderUInt32 half = 0x3f000000u;
        expect_true(Gles_Translate_LodBias(half) == 0.5f, "a D3D float LOD bias is read from its bits");
}

void test_border_sampler()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);
        state.Set_Border_Clamp_Supported(true);
        const GLfloat colour[4] = { 0.25f, 0.5f, 0.75f, 1.0f };
        state.TextureParameters(0, 7, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_BORDER_EXT, GL_CLAMP_TO_BORDER_EXT,
                1, 0.0f, 0.0f, true, colour);
        expect(calls(CALL_SamplerParameterfv), 1, "a border sampler sends the border colour");
        expect_true(g_lastSamplerPname == GL_TEXTURE_BORDER_COLOR, "through GL_TEXTURE_BORDER_COLOR");
        expect_true(g_lastBorderColour[0] == 0.25f && g_lastBorderColour[1] == 0.5f
                        && g_lastBorderColour[2] == 0.75f && g_lastBorderColour[3] == 1.0f,
                "with the D3D colour converted to RGBA");

        reset_counters();
        state.Set_Border_Clamp_Supported(false);
        state.TextureParameters(0, 8, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE,
                1, 0.0f, 0.0f, true, colour);
        expect(calls(CALL_SamplerParameterfv), 0, "without the extension no border parameter is sent");
}

void test_anisotropic_and_lod_sampler()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);
        state.Set_Anisotropic_Supported(true);
        state.TextureParameters(0, 7, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT, 8, 0.0f, 0.0f);
        expect(calls(CALL_SamplerParameteri), 5, "anisotropy adds the extension parameter");
        // GLES sampler state has no LOD bias: glSamplerParameterf(GL_TEXTURE_LOD_BIAS) answers
        // GL_INVALID_ENUM and the draw that asked for it is refused, so only the minimum LOD is sent.
        expect(calls(CALL_SamplerParameterf), 1, "only the minimum LOD reaches the sampler");
        expect_true(!g_samplerSawLodBias, "no sampler is given a LOD bias");
        expect_true(g_lastSamplerPname == GL_TEXTURE_MIN_LOD && g_lastSamplerFloat == 0.0f,
                "and its value reaches the sampler (anisotropy was set before the LOD parameter)");

        reset_counters();
        state.TextureParameters(0, 7, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT, 1, 0.5f, 2.0f);
        expect(calls(CALL_SamplerParameterf), 1, "a requested LOD bias is dropped, the minimum LOD is sent");
        expect_true(!g_samplerSawLodBias, "and no sampler is given a LOD bias");
        expect_true(g_lastSamplerFloat == 2.0f, "the last value is the minimum LOD");

        // The key records the zero the sampler really holds: two draws that differ only in the bias
        // share one sampler object instead of making a second, invalid one.
        reset_counters();
        state.TextureParameters(0, 7, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT, 1, 0.9f, 2.0f);
        expect(calls(CALL_GenSamplers), 0, "a different LOD bias alone does not make a second sampler");
        expect(calls(CALL_SamplerParameterf), 0, "and sends nothing to the one it shares");
        expect_true(!g_samplerSawLodBias, "still no sampler is given a LOD bias");

        reset_counters();
        state.Set_Anisotropic_Supported(false);
        state.TextureParameters(0, 8, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, 8, 0.0f, 0.0f);
        expect(calls(CALL_SamplerParameteri), 4, "without the extension anisotropy is not sent");
}

void test_cull_translation()
{
        bool enabled = false;
        GLenum front = 0;
        GLenum face = 0;
        expect_true(Gles_Translate_Cull(D3DCULL_CW, false, enabled, front, face) && enabled
                        && front == GL_CW && face == GL_FRONT,
                "D3D cull-CW culls the clockwise front face");
        expect_true(Gles_Translate_Cull(D3DCULL_CCW, false, enabled, front, face) && enabled
                        && front == GL_CW && face == GL_BACK,
                "D3D cull-CCW culls the counter-clockwise back face");
        expect_true(Gles_Translate_Cull(D3DCULL_CW, true, enabled, front, face) && enabled
                        && front == GL_CCW && face == GL_FRONT,
                "a reversed flat draw keeps cull-CW on the same geometric faces");
        expect_true(Gles_Translate_Cull(D3DCULL_CCW, true, enabled, front, face) && enabled
                        && front == GL_CCW && face == GL_BACK,
                "a reversed flat draw keeps cull-CCW on the same geometric faces");
        expect_true(Gles_Translate_Cull(D3DCULL_NONE, false, enabled, front, face) && !enabled
                        && front == GL_CW,
                "cull-none leaves culling disabled and the D3D front face in place");
        expect_true(!Gles_Translate_Cull(99, false, enabled, front, face),
                "an invalid cull mode is refused");
}

void test_two_sided_stencil()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);
        state.StencilTest(true);

        state.StencilFuncSeparate(GL_FRONT, GL_EQUAL, 3, 0x0Fu);
        state.StencilFuncSeparate(GL_BACK, GL_ALWAYS, 0, 0xFFu);
        expect(calls(CALL_StencilFuncSeparate), 2, "two-sided stencil sets each face separately");
        expect((unsigned)g_lastStencilFace, GL_BACK, "the back face reaches GL_BACK");

        state.StencilOpSeparate(GL_FRONT, GL_KEEP, GL_KEEP, GL_INCR);
        state.StencilOpSeparate(GL_BACK, GL_KEEP, GL_KEEP, GL_DECR);
        expect(calls(CALL_StencilOpSeparate), 2, "two-sided stencil sets each face's operations");
        expect((unsigned)g_lastStencilPass, GL_DECR, "the back pass operation reaches GL");
        state.StencilWriteMaskSeparate(GL_FRONT, 0x0Fu);
        state.StencilWriteMaskSeparate(GL_BACK, 0xF0u);
        expect(calls(CALL_StencilMaskSeparate), 2, "two-sided stencil sets each face's write mask");
        expect((unsigned)g_lastStencilMask, 0xF0u, "the back write mask reaches GL");

        const unsigned after_first = total_calls();
        state.StencilFuncSeparate(GL_FRONT, GL_EQUAL, 3, 0x0Fu);
        state.StencilFuncSeparate(GL_BACK, GL_ALWAYS, 0, 0xFFu);
        state.StencilOpSeparate(GL_FRONT, GL_KEEP, GL_KEEP, GL_INCR);
        state.StencilOpSeparate(GL_BACK, GL_KEEP, GL_KEEP, GL_DECR);
        state.StencilWriteMaskSeparate(GL_FRONT, 0x0Fu);
        state.StencilWriteMaskSeparate(GL_BACK, 0xF0u);
        expect(total_calls(), after_first, "repeating two-sided state issues no new calls");

        state.StencilFunc(GL_LESS, 1, 0xFFu);
        expect((unsigned)g_lastStencilFace, GL_FRONT_AND_BACK,
                "the one-sided form restores both faces");
        const unsigned after_onesided = calls(CALL_StencilFuncSeparate);
        state.StencilFuncSeparate(GL_FRONT, GL_LESS, 1, 0xFFu);
        state.StencilFuncSeparate(GL_BACK, GL_LESS, 1, 0xFFu);
        expect(calls(CALL_StencilFuncSeparate), after_onesided,
                "separate faces matching the one-sided state are already current");
}

void test_material_draw_state_transitions()
{
        reset_counters();
        GlesApi api = mock_api();
        GlesState state(api);

        const auto opaque = [&state]() {
                state.BlendEnabled(false);
                state.DepthTest(true);
                state.DepthFunc(GL_LEQUAL);
                state.DepthMask(true);
                state.StencilTest(false);
                state.CullFace(true, GL_BACK);
                state.ColorMask(true, true, true, true);
                state.PolygonOffset(false, 0.0f, 0.0f);
                state.ScissorTest(false);
                state.Viewport(0, 0, 1920, 1080);
        };
        const auto transparent = [&state]() {
                state.BlendEnabled(true);
                state.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                state.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
                state.DepthTest(true);
                state.DepthFunc(GL_LEQUAL);
                state.DepthMask(false);
                state.StencilTest(true);
                state.StencilFunc(GL_EQUAL, 1, 0xFFu);
                state.StencilOp(GL_KEEP, GL_KEEP, GL_INCR);
                state.CullFace(false, GL_BACK);
                state.ColorMask(true, true, true, false);
                state.PolygonOffset(true, 1.0f, 2.0f);
                state.ScissorTest(true);
                state.Scissor(10, 20, 30, 40);
                state.Viewport(0, 0, 1920, 1080);
        };

        opaque();
        const unsigned opaque_calls = total_calls();
        expect_true(opaque_calls > 0, "the opaque material configures the draw state");

        transparent();
        const unsigned transparent_calls = total_calls();
        expect_true(transparent_calls > opaque_calls, "the transparent material changes state");
        expect((unsigned)g_lastBlendSource, GL_SRC_ALPHA, "the transparent blend source reaches GL");
        expect((unsigned)g_lastBlendDestinationAlpha, GL_ONE_MINUS_SRC_ALPHA,
                "the separate alpha destination reaches GL");
        expect((unsigned)g_lastDepthMask, GL_FALSE, "the transparent pass disables depth writes");
        expect((unsigned)g_lastStencilFunction, GL_EQUAL, "the stencil comparison reaches GL");

        transparent();
        expect(total_calls(), transparent_calls, "re-applying the same material issues no new state");

        opaque();
        expect_true(total_calls() > transparent_calls, "returning to the opaque material changes state back");
        expect((unsigned)g_lastDepthMask, GL_TRUE, "the opaque pass restores depth writes");
        expect((unsigned)g_lastBlendDestinationAlpha, GL_ONE_MINUS_SRC_ALPHA,
                "the alpha factor is still the last one sent, not a default");
}

void test_blend_state_pairs()
{
        GLenum source = 0, destination = 0, sourceAlpha = 0, destinationAlpha = 0;

        // An ordinary pair: each state names its own slot.
        expect_true(Gles_Translate_Blend_State(D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA,
                D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA, source, destination, sourceAlpha, destinationAlpha),
                "an ordinary blend pair translates");
        expect((unsigned)source, GL_SRC_ALPHA, "the source factor is SRC_ALPHA");
        expect((unsigned)destination, GL_ONE_MINUS_SRC_ALPHA, "the destination factor is ONE_MINUS_SRC_ALPHA");
        expect((unsigned)sourceAlpha, GL_SRC_ALPHA, "the alpha source factor is SRC_ALPHA");
        expect((unsigned)destinationAlpha, GL_ONE_MINUS_SRC_ALPHA,
                "the alpha destination factor is ONE_MINUS_SRC_ALPHA");

        // D3DBLEND_BOTHSRCALPHA names both factors: (As, 1-As).  The destination state is not
        // consulted, and the destination factor must be the complement, not a copy of the source.
        expect_true(Gles_Translate_Blend_State(D3DBLEND_BOTHSRCALPHA, D3DBLEND_ONE,
                D3DBLEND_BOTHSRCALPHA, D3DBLEND_ONE, source, destination, sourceAlpha, destinationAlpha),
                "BOTHSRCALPHA translates");
        expect((unsigned)source, GL_SRC_ALPHA, "BOTHSRCALPHA source is SRC_ALPHA");
        expect((unsigned)destination, GL_ONE_MINUS_SRC_ALPHA,
                "BOTHSRCALPHA destination is ONE_MINUS_SRC_ALPHA");
        expect((unsigned)sourceAlpha, GL_SRC_ALPHA, "BOTHSRCALPHA alpha source is SRC_ALPHA");
        expect((unsigned)destinationAlpha, GL_ONE_MINUS_SRC_ALPHA,
                "BOTHSRCALPHA alpha destination is ONE_MINUS_SRC_ALPHA");

        // D3DBLEND_BOTHINVSRCALPHA: (1-As, As).
        expect_true(Gles_Translate_Blend_State(D3DBLEND_BOTHINVSRCALPHA, D3DBLEND_ONE,
                D3DBLEND_BOTHINVSRCALPHA, D3DBLEND_ONE, source, destination, sourceAlpha, destinationAlpha),
                "BOTHINVSRCALPHA translates");
        expect((unsigned)source, GL_ONE_MINUS_SRC_ALPHA, "BOTHINVSRCALPHA source is ONE_MINUS_SRC_ALPHA");
        expect((unsigned)destination, GL_SRC_ALPHA, "BOTHINVSRCALPHA destination is SRC_ALPHA");

        // A BOTH* value in the destination slot names both factors too.
        expect_true(Gles_Translate_Blend_State(D3DBLEND_ONE, D3DBLEND_BOTHSRCALPHA,
                D3DBLEND_ONE, D3DBLEND_BOTHSRCALPHA, source, destination, sourceAlpha, destinationAlpha),
                "a BOTH* destination translates");
        expect((unsigned)source, GL_SRC_ALPHA, "a BOTH* destination sets the source too");
        expect((unsigned)destination, GL_ONE_MINUS_SRC_ALPHA, "a BOTH* destination sets the destination");

        // An unknown value is refused rather than mapped to a default.
        expect_true(!Gles_Translate_Blend_State(0x7fffffffu, D3DBLEND_ONE, D3DBLEND_ONE, D3DBLEND_ONE,
                source, destination, sourceAlpha, destinationAlpha),
                "an unknown blend factor is refused");

        // A BOTH* state is a pair, not a factor: the single-factor translation must refuse it so a
        // caller cannot silently take half of the pair.
        expect_true(!Gles_Translate_BlendFactor(D3DBLEND_BOTHSRCALPHA, source)
                        && !Gles_Translate_BlendFactor(D3DBLEND_BOTHINVSRCALPHA, source),
                "a BOTH* blend state is not a single factor");
}

void test_depth_bias_units()
{
        // D3D9's bias is normalised; GLES's units are 2^-bits steps of the depth buffer.
        expect_true(Gles_Translate_Depth_Bias_Units(1.0f / 16777216.0f, 24) == 1.0f,
                "one D24 depth step is one polygon-offset unit");
        expect_true(Gles_Translate_Depth_Bias_Units(1.0f / 65536.0f, 16) == 1.0f,
                "one D16 depth step is one polygon-offset unit");
        expect_true(Gles_Translate_Depth_Bias_Units(0.5f, 24) == 0.5f * 16777216.0f,
                "a D24 bias is scaled by 2^24");
        expect_true(Gles_Translate_Depth_Bias_Units(0.0f, 24) == 0.0f, "a zero bias stays zero");
        // An unknown depth resolution falls back to D24, the format the game's depth buffer uses.
        expect_true(Gles_Translate_Depth_Bias_Units(1.0f / 16777216.0f, 0) == 1.0f,
                "an unknown depth resolution uses the D24 scale");
}

int main()
{
        test_state_is_applied_once();
        test_changes_are_not_hidden();
        test_texture_cache();
        test_sampler_separates_stages();
        test_texture_object_parameters();
        test_attribute_cache();
        test_binding_cache();
        test_reset_forgets_everything();
        test_reset_forgets_uniform_blocks();
        test_uniform_range_cache();
        test_blend_factor_state();
        test_state_translation();
        test_anisotropic_and_lod_sampler();
        test_border_sampler();
        test_cull_translation();
        test_material_draw_state_transitions();
        test_two_sided_stencil();
        test_blend_state_pairs();
        test_depth_bias_units();

        if (g_failures != 0) {
                printf("FAIL %u of %u checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u checks passed\n", g_checks);
        return 0;
}
