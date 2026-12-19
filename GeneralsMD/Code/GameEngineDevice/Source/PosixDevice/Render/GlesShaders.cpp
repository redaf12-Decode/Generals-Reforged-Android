// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GLSL ES programs for the GLES backend.  See GlesShaders.h.

#include "GlesShaders.h"

#include "GlesPixelBlockPolicy.h"
#include "GlesProgramText.h"
#include "GlesTexCoord.h"
#include "SdlConstants.h"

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
#include <sys/stat.h>
#include <vector>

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

// The engine vertex programs this backend transcribes write two meaningful texture coordinates:
// trees/grass write TexCoord0 from the mesh and TexCoord1 from the light map, and
// write_unused_coordinates fills TexCoord2/3 with zero.  A fixed pixel half with a third stage
// would link but sample (0, 0), so the pair is refused (GLES-VI-01).  A future vertex program with
// more coordinates extends this table.
unsigned engine_vertex_texcoords(int engine)
{
        switch ((EngineShaderProgram)engine) {
                case ENGINE_SHADER_TREES:
                case ENGINE_SHADER_GRASS:
                        return 2;
                default:
                        return MAXIMUM_VERTEX_STAGES;
        }
}

} // namespace

GlesShaders::GlesShaders(GlesApi &api) :
        Profiling(false),
        Reporter(NULL),
        ReporterUser(NULL),
        BuildGenerateMs(0.0),
        BuildTranslateMs(0.0),
        BuildCompileMs(0.0),
        Api(api),
        Built(0),
        Refused(0),
        Found(0),
        LookupMs(0.0),
        GenerateMs(0.0),
        TranslateMs(0.0),
        CompileMs(0.0),
        LinkMs(0.0),
        BinaryCache(-1),
        BinaryHits(0),
        BinaryWrites(0)
{
}

bool GlesShaders::Binary_Cache_Ready()
{
        if (BinaryCache >= 0) {
                return BinaryCache == 1;
        }
        BinaryCache = 0;
        const char *off = getenv("ZH_GLES_PROGRAM_CACHE");
        if (off != NULL && off[0] == '0') {
                return false;
        }
        if (Api.GetProgramBinary == NULL || Api.ProgramBinary == NULL || Api.ProgramParameteri == NULL
                        || Api.GetString == NULL || Api.GetIntegerv == NULL) {
                return false;
        }
        GLint formats = 0;
        Api.GetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
        if (formats <= 0) {
                fprintf(stderr, "GlesShaders: program-binary cache off (the driver offers no binary format)\n");
                return false;
        }
        const char *root = getenv("ZH_USER_DATA_DIR");
        if (root == NULL || root[0] == '\0') {
                return false;
        }
        BinaryDirectory = std::string(root) + "/gles-program-cache";
        mkdir(BinaryDirectory.c_str(), 0700);
        struct stat info;
        if (stat(BinaryDirectory.c_str(), &info) != 0 || !S_ISDIR(info.st_mode)) {
                return false;
        }
        const GLubyte *renderer = Api.GetString(GL_RENDERER);
        const GLubyte *version = Api.GetString(GL_VERSION);
        BinaryDriver = std::string(renderer != NULL ? (const char *)renderer : "?") + "|"
                + (version != NULL ? (const char *)version : "?");
        BinaryCache = 1;
        fprintf(stderr, "GlesShaders: program-binary cache on dir=%s formats=%d\n",
                BinaryDirectory.c_str(), (int)formats);
        return true;
}

std::string GlesShaders::Binary_Path(const std::string &vertex_text, const std::string &pixel_text)
{
        // Two independent FNV-1a 64 hashes: a 128-bit name makes a collision between two programs
        // of one install a non-event, and a wrong binary is still caught by the stored texts below.
        Uint64 a = 1469598103934665603ULL, b = 1099511628211ULL ^ 0x9E3779B97F4A7C15ULL;
        const std::string *parts[3] = { &BinaryDriver, &vertex_text, &pixel_text };
        for (int p = 0; p < 3; ++p) {
                const std::string &text = *parts[p];
                for (size_t i = 0; i < text.size(); ++i) {
                        a = (a ^ (unsigned char)text[i]) * 1099511628211ULL;
                        b = (b ^ (unsigned char)text[i]) * 0x100000001B3ULL + 0x2545F4914F6CDD1DULL;
                }
                a = (a ^ 0xFFu) * 1099511628211ULL;
                b = (b ^ 0xFFu) * 0x100000001B3ULL;
        }
        char name[64];
        snprintf(name, sizeof(name), "/%016llx%016llx.bin", (unsigned long long)a, (unsigned long long)b);
        return BinaryDirectory + name;
}

namespace {
const unsigned kBinaryMagic = 0x31424C47u;      // "GLB1"
}

bool GlesShaders::Load_Binary(GLuint program, const std::string &path)
{
        FILE *file = fopen(path.c_str(), "rb");
        if (file == NULL) {
                return false;
        }
        unsigned header[3] = { 0, 0, 0 };       // magic, format, length
        bool ok = fread(header, sizeof(header), 1, file) == 1 && header[0] == kBinaryMagic
                && header[2] > 0 && header[2] < (64u << 20);
        std::vector<unsigned char> data;
        if (ok) {
                data.resize(header[2]);
                ok = fread(&data[0], 1, data.size(), file) == data.size();
        }
        fclose(file);
        if (!ok) {
                remove(path.c_str());
                return false;
        }
        Api.ProgramBinary(program, (GLenum)header[1], &data[0], (GLsizei)data.size());
        GLint status = 0;
        Api.GetProgramiv(program, GL_LINK_STATUS, &status);
        if (!status) {
                // A driver update that kept its version string, or a truncated write: rebuild and
                // overwrite.
                remove(path.c_str());
                return false;
        }
        return true;
}

void GlesShaders::Save_Binary(GLuint program, const std::string &path)
{
        GLint length = 0;
        Api.GetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &length);
        if (length <= 0 || length >= (64 << 20)) {
                return;
        }
        std::vector<unsigned char> data((size_t)length);
        GLsizei written = 0;
        GLenum format = 0;
        Api.GetProgramBinary(program, length, &written, &format, &data[0]);
        if (written <= 0) {
                return;
        }
        // Written beside and renamed, so a process killed mid-write never leaves a half file under
        // the real name.
        const std::string temporary = path + ".tmp";
        FILE *file = fopen(temporary.c_str(), "wb");
        if (file == NULL) {
                return;
        }
        const unsigned header[3] = { kBinaryMagic, (unsigned)format, (unsigned)written };
        const bool ok = fwrite(header, sizeof(header), 1, file) == 1
                && fwrite(&data[0], 1, (size_t)written, file) == (size_t)written;
        if (fclose(file) != 0 || !ok || rename(temporary.c_str(), path.c_str()) != 0) {
                remove(temporary.c_str());
                return;
        }
        ++BinaryWrites;
}

GlesShaders::~GlesShaders()
{
        Release_All();
}

void GlesShaders::Release_All()
{
        for (std::map<std::string, GlesProgram>::iterator it = Programs.begin(); it != Programs.end(); ++it) {
                if (it->second.Program != 0 && Api.DeleteProgram != NULL) {
                        Api.DeleteProgram(it->second.Program);
                }
        }
        Programs.clear();
        // The cache holds pointers into the map, so it cannot outlive its contents.
        Quick.Clear();
}

const GlesProgram &GlesShaders::Program(int vertexEngine, const VertexPipelineDescription &vertex,
        int pixelEngine, const CombinerDescription &combiner)
{
        const bool engineVertex = vertexEngine >= 0;
        const bool enginePixel = pixelEngine >= 0;

        // The hot path: the key's own bytes, hashed, compared against the cache.  No string, no
        // allocation, and the description an engine half was handed is not part of it.
        // Two clock reads per draw is nothing against a build and not nothing against 2000 draws a
        // frame, so the lookup is only timed while the profiler asked for numbers.
        const Uint64 lookupStart = Profiling ? SDL_GetTicksNS() : 0;
        GlesProgramKey identity;
        const bool keyComplete = Gles_Program_Key(identity, vertexEngine, vertex, pixelEngine, combiner);
        const GlesProgram *memoized = keyComplete ? Quick.Find(identity) : NULL;
        if (Profiling) {
                LookupMs += (double)(SDL_GetTicksNS() - lookupStart) / 1.0e6;
        }
        if (memoized != NULL) {
                return *memoized;
        }

        // The build's own numbers start at zero: a fixed-function build never translates, and must
        // not report the previous build's translation.
        BuildGenerateMs = BuildTranslateMs = BuildCompileMs = 0.0;
        std::string vertexKey;
        if (engineVertex) {
                vertexKey = std::string("engine:") + EngineShader_Name((EngineShaderProgram)vertexEngine);
        } else {
                vertexKey = Gles_Vertex_Text_Key(vertex);
        }
        std::string pixelKey;
        if (enginePixel) {
                pixelKey = std::string("engine:") + EngineShader_Name((EngineShaderProgram)pixelEngine);
                // The pipeline flags are written into an engine pixel program, so they are part of it.
                pixelKey += CombinerShader_Pipeline_Key(combiner.PixelPipeline);
                if (combiner.FlatShading) {
                        pixelKey += ":FF";
                }
        } else {
                pixelKey = Gles_Combiner_Text_Key(combiner);
        }
        const std::string key = std::string(BACKEND_TAG) + ":v:" + vertexKey + "|p:" + pixelKey;

        std::map<std::string, GlesProgram>::iterator existing = Programs.find(key);
        if (keyComplete && existing != Programs.end()) {
                // Already compiled: the table was emptied by a context change, the programs were not.
                ++Found;
                Quick.Insert(identity, &existing->second);
                return existing->second;
        }

        std::string vertexText, pixelText, refusal, vertexHlsl, pixelHlsl;
        bool ok = keyComplete;
        GlesProgramRefusalPhase refusalPhase = GLES_PROGRAM_REFUSAL_NONE;
        GlesShaderStage refusalStage = GLES_SHADER_STAGE_NONE;
        if (!keyComplete) {
                // The binary key is a fixed-size buffer sized to the builder's computed maximum, so
                // this is a builder/buffer disagreement, not a content case.  Refuse rather than key
                // a partial identity; the text key still records why.
                refusal = "the program key does not fit its buffer";
                refusalPhase = GLES_PROGRAM_REFUSAL_KEY;
                refusalStage = GLES_SHADER_STAGE_BOTH;
        }
        const Uint64 generateStart = SDL_GetTicksNS();
        if (ok) {
                if (engineVertex) {
                        if (!EngineShader_Vertex_Program((EngineShaderProgram)vertexEngine, vertexHlsl, VERTEX_SHADER_TARGET_GLES)) {
                                refusal = std::string("no GLES transcription for the engine vertex program ")
                                        + EngineShader_Name((EngineShaderProgram)vertexEngine);
                                refusalPhase = GLES_PROGRAM_REFUSAL_TRANSLATE;
                                refusalStage = GLES_SHADER_STAGE_VERTEX;
                                ok = false;
                        }
                } else if (!Gles_Fixed_Function_Vertex_GLSL(vertex, vertexText, refusal)) {
                        refusalPhase = GLES_PROGRAM_REFUSAL_GENERATE;
                        refusalStage = GLES_SHADER_STAGE_VERTEX;
                        ok = false;
                }
        }
        if (ok) {
                if (enginePixel) {
                        if (!EngineShader_Pixel_Program((EngineShaderProgram)pixelEngine, combiner.PixelPipeline, pixelHlsl,
                                COMBINER_SHADER_TARGET_GLES, false, false, combiner.FlatShading)) {
                                refusal = std::string("no GLES transcription for the engine pixel program ")
                                        + EngineShader_Name((EngineShaderProgram)pixelEngine);
                                refusalPhase = GLES_PROGRAM_REFUSAL_TRANSLATE;
                                refusalStage = GLES_SHADER_STAGE_PIXEL;
                                ok = false;
                        }
                } else if (engineVertex
                        && Gles_Shader_Mixed_TexCoord_Refused(engine_vertex_texcoords(vertexEngine), combiner.StageCount)) {
                        refusal = "the fixed pixel program reads more texture coordinates than the engine vertex program writes";
                        refusalPhase = GLES_PROGRAM_REFUSAL_GENERATE;
                        refusalStage = GLES_SHADER_STAGE_PIXEL;
                        ok = false;
                } else if (!Gles_Fixed_Function_Pixel_GLSL(combiner, pixelText, refusal)) {
                        refusalPhase = GLES_PROGRAM_REFUSAL_GENERATE;
                        refusalStage = GLES_SHADER_STAGE_PIXEL;
                        ok = false;
                }
        }
        BuildGenerateMs = (double)(SDL_GetTicksNS() - generateStart) / 1.0e6;
        GenerateMs += BuildGenerateMs;

        if (ok && (engineVertex || enginePixel)) {
                const Uint64 translateStart = SDL_GetTicksNS();
                if (engineVertex && !translate_hlsl(vertexHlsl, true, vertexText, refusal)) {
                        refusal = "engine vertex program: " + refusal;
                        refusalPhase = GLES_PROGRAM_REFUSAL_TRANSLATE;
                        refusalStage = GLES_SHADER_STAGE_VERTEX;
                        ok = false;
                }
                if (ok && enginePixel && !translate_hlsl(pixelHlsl, false, pixelText, refusal)) {
                        refusal = "engine pixel program: " + refusal;
                        refusalPhase = GLES_PROGRAM_REFUSAL_TRANSLATE;
                        refusalStage = GLES_SHADER_STAGE_PIXEL;
                        ok = false;
                }
                BuildTranslateMs = (double)(SDL_GetTicksNS() - translateStart) / 1.0e6;
                TranslateMs += BuildTranslateMs;
        }

        if (!ok) {
                // Kept, not retried: a description the generator or the translator refuses is refused
                // once, and every later draw asking for it reads the reason from the cache.
                GlesProgram refused;
                refused.Key = key;
                refused.Refusal = refusal;
                refused.RefusalPhase = refusalPhase;
                refused.RefusalStage = refusalStage;
                refused.EngineVertexName = engineVertex
                        ? EngineShader_Name((EngineShaderProgram)vertexEngine) : "fixed-function";
                refused.EnginePixelName = enginePixel
                        ? EngineShader_Name((EngineShaderProgram)pixelEngine) : "fixed-function";
                refused.GenerateMs = BuildGenerateMs;
                refused.TranslateMs = BuildTranslateMs;
                ++Refused;
                fprintf(stderr, "GlesShaders: program %s refused engine=%s|%s "
                        "generate=%.3f translate=%.3f: %s\n", key.c_str(),
                        refused.EngineVertexName.c_str(), refused.EnginePixelName.c_str(),
                        refused.GenerateMs, refused.TranslateMs, refusal.c_str());
                GlesProgram &stored = Programs[key] = refused;
                if (keyComplete) {
                        Quick.Insert(identity, &stored);
                }
                return stored;
        }
        GlesProgram &made = Make(key, vertexText, pixelText, engineVertex, enginePixel,
                engineVertex ? EngineShader_Name((EngineShaderProgram)vertexEngine) : "fixed-function",
                enginePixel ? EngineShader_Name((EngineShaderProgram)pixelEngine) : "fixed-function");
        Quick.Insert(identity, &made);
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
        bool engine_vertex, bool engine_pixel, const char *engine_vertex_name, const char *engine_pixel_name)
{
        GlesProgram &program = Programs[key];
        program.Key = key;
        program.Program = 0;
        program.RefusalPhase = GLES_PROGRAM_REFUSAL_NONE;
        program.RefusalStage = GLES_SHADER_STAGE_NONE;
        program.EngineVertexName = engine_vertex_name != NULL ? engine_vertex_name : "fixed-function";
        program.EnginePixelName = engine_pixel_name != NULL ? engine_pixel_name : "fixed-function";
        GLuint linked = Api.CreateProgram();
        std::string log;
        bool ok = linked != 0;
        if (!ok) {
                program.RefusalPhase = GLES_PROGRAM_REFUSAL_COMPILE;
                program.RefusalStage = GLES_SHADER_STAGE_BOTH;
        }
        const bool binaryCache = ok && Binary_Cache_Ready();
        const std::string binaryPath = binaryCache ? Binary_Path(vertex_text, pixel_text) : std::string();
        bool fromBinary = false;
        const Uint64 compileStart = SDL_GetTicksNS();
        if (binaryCache) {
                fromBinary = Load_Binary(linked, binaryPath);
                if (fromBinary) {
                        ++BinaryHits;
                } else {
                        // A refused binary leaves the object in an unspecified link state; start clean.
                        Api.DeleteProgram(linked);
                        linked = Api.CreateProgram();
                        ok = linked != 0;
                }
        }
        if (ok && !fromBinary) {
                program.RefusalStage = GLES_SHADER_STAGE_VERTEX;
                if (!Compile_Stage(linked, GL_VERTEX_SHADER, vertex_text, log)) {
                        program.RefusalPhase = GLES_PROGRAM_REFUSAL_COMPILE;
                        ok = false;
                }
        }
        if (ok && !fromBinary) {
                program.RefusalStage = GLES_SHADER_STAGE_PIXEL;
                if (!Compile_Stage(linked, GL_FRAGMENT_SHADER, pixel_text, log)) {
                        program.RefusalPhase = GLES_PROGRAM_REFUSAL_COMPILE;
                        ok = false;
                }
        }
        BuildCompileMs = (double)(SDL_GetTicksNS() - compileStart) / 1.0e6;
        CompileMs += BuildCompileMs;
        const Uint64 linkStart = SDL_GetTicksNS();
        if (ok && !fromBinary) {
                if (binaryCache) {
                        Api.ProgramParameteri(linked, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, 1);
                }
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
                        program.RefusalPhase = GLES_PROGRAM_REFUSAL_LINK;
                        program.RefusalStage = GLES_SHADER_STAGE_BOTH;
                        ok = false;
                }
        }
        if (!ok) {
                LinkMs += (double)(SDL_GetTicksNS() - linkStart) / 1.0e6;
                if (linked != 0) Api.DeleteProgram(linked);
                program.Refusal = log.empty() ? "the driver refused the program" : log;
                program.GenerateMs = BuildGenerateMs;
                program.TranslateMs = BuildTranslateMs;
                program.CompileMs = BuildCompileMs;
                ++Refused;
                Dump(key, vertex_text, pixel_text);
                fprintf(stderr, "GlesShaders: program %s refused engine=%s|%s "
                        "generate=%.3f translate=%.3f compile=%.3f: %s\n", key.c_str(),
                        program.EngineVertexName.c_str(), program.EnginePixelName.c_str(),
                        program.GenerateMs, program.TranslateMs, program.CompileMs,
                        program.Refusal.c_str());
                return program;
        }
        program.Program = linked;
        if (binaryCache && !fromBinary) {
                Save_Binary(linked, binaryPath);
        }
        Introspect(program, engine_vertex, engine_pixel);
        const double linkMs = (double)(SDL_GetTicksNS() - linkStart) / 1.0e6;
        LinkMs += linkMs;
        program.GenerateMs = BuildGenerateMs;
        program.TranslateMs = BuildTranslateMs;
        program.CompileMs = BuildCompileMs;
        program.LinkMs = linkMs;
        if (!engine_pixel) {
                unsigned uploadBytes = 0;
                std::string blockRefusal;
                if (!Gles_Fixed_Pixel_Block_Upload(program.PixelBlockBytes,
                                (unsigned)sizeof(SdlPixelConstants), uploadBytes, blockRefusal)) {
                        Api.DeleteProgram(linked);
                        program.Program = 0;
                        program.Refusal = blockRefusal;
                        program.RefusalPhase = GLES_PROGRAM_REFUSAL_POLICY;
                        program.RefusalStage = GLES_SHADER_STAGE_PIXEL;
                        ++Refused;
                        Dump(key, vertex_text, pixel_text);
                        fprintf(stderr, "GlesShaders: program %s refused engine=%s|%s "
                                "generate=%.3f translate=%.3f compile=%.3f link=%.3f: %s\n", key.c_str(),
                                program.EngineVertexName.c_str(), program.EnginePixelName.c_str(),
                                program.GenerateMs, program.TranslateMs, program.CompileMs, program.LinkMs,
                                program.Refusal.c_str());
                        return program;
                }
        }
        ++Built;
        // One line per linked program, not per draw: the id and the key identify the program a
        // FIRST_DRAW_SUBMITTED line names, and the block sizes catch a translator that dropped a
        // uniform block.  Compile and link failures already carry the driver's info log above.
        fprintf(stderr, "GlesShaders: program %s linked id=%u engine=%s|%s "
                "generate=%.3f translate=%.3f compile=%.3f link=%.3f "
                "vertex_block=%d(%u) pixel_block=%d(%u) attributes=%u binary=%s\n",
                key.c_str(), (unsigned)program.Program, program.EngineVertexName.c_str(),
                program.EnginePixelName.c_str(), program.GenerateMs, program.TranslateMs,
                program.CompileMs, program.LinkMs, program.VertexBlock, program.VertexBlockBytes,
                program.PixelBlock, program.PixelBlockBytes, program.ActiveAttributes,
                fromBinary ? "cache" : (binaryCache ? "stored" : "off"));
        if (Reporter != NULL) {
                // Named once per build, which is rare: one variant that costs 40 ms is the thing a
                // frame average hides.
                Reporter(ReporterUser, key.c_str(), BuildGenerateMs, BuildTranslateMs, BuildCompileMs, linkMs);
        }
        return program;
}

void GlesShaders::Introspect(GlesProgram &program, bool engine_vertex, bool engine_pixel)
{
        (void)engine_pixel;
        const char *vertexBlock = engine_vertex ? "EngineConstants" : "VertexPipeline";
        // Both pixel generators declare CombinerConstants: the fixed-function GLSL and the GLES
        // transcription write the three fields the device can fill.
        const char *pixelBlock = "CombinerConstants";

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
        program.StageVFlipLocation = Api.GetUniformLocation(program.Program, "GlesStageVFlip");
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
        // The vertex layout is generated with explicit locations; record what the driver actually
        // exposed so a dropped attribute is visible in the program report instead of a black draw.
        static const char *const attribute_names[9] = {
                "aPosition", "aNormal", "aDiffuse", "aSpecular",
                "aTexCoord0", "aTexCoord1", "aTexCoord2", "aTexCoord3", "aPointSize"
        };
        GLint active_attributes = 0;
        Api.GetProgramiv(program.Program, GL_ACTIVE_ATTRIBUTES, &active_attributes);
        program.ActiveAttributes = active_attributes > 0 ? (unsigned)active_attributes : 0;
        for (unsigned attribute = 0; attribute < 9; ++attribute) {
                program.AttributeLocation[attribute] = Api.GetAttribLocation(program.Program, attribute_names[attribute]);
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
        if (const char *position = GlesTexCoord::Position_Refusal(fvf)) {
                refusal = position;
                return false;
        }
        const RenderUInt32 position = fvf & D3DFVF_POSITION_MASK;
        const auto add = [&layout](GLuint location, GLint components, GLenum type, GLboolean normalised, unsigned at) {
                if (layout.Count >= Layout::MAXIMUM) return;
                Attribute &attribute = layout.Attributes[layout.Count++];
                attribute.Location = location;
                attribute.Components = components;
                attribute.Type = type;
                attribute.Normalised = normalised;
                attribute.Offset = at;
                if (location < 32) {
                        layout.UsedLocations |= 1u << location;
                }
        };
        if (position == D3DFVF_XYZ) {
                add(0, 3, GL_FLOAT, GL_FALSE, offset);
                offset += 12;
        } else if (position == D3DFVF_XYZRHW) {
                add(0, 4, GL_FLOAT, GL_FALSE, offset);
                offset += 16;
        } else {
                // Position_Refusal above is the authority; this is unreachable unless that rule and
                // this switch disagree, which the fixed-function matrix test checks.
                refusal = "an unsupported position format";
                return false;
        }
        if (fvf & D3DFVF_NORMAL) {
                add(1, 3, GL_FLOAT, GL_FALSE, offset);
                offset += 12;
        }
        if (fvf & D3DFVF_PSIZE) {
                add(8, 1, GL_FLOAT, GL_FALSE, offset);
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
        const unsigned texcoordSets = GlesTexCoord::Set_Count(fvf);
        if (texcoordSets > 4) {
                // The generated program has four texture inputs at locations 4..7.  A larger FVF
                // would leave its extra sets in the stride but not in the layout, so every vertex
                // after the fourth would be read from the wrong bytes; refuse it instead.
                refusal = "more than four texture coordinate sets";
                return false;
        }
        for (unsigned set = 0; set < texcoordSets; ++set) {
                // The width the FVF declares, so the attribute, the GLSL input and the byte offsets agree:
                // a one-float set is a float and a four-float one a vec4.  GlesTexCoord owns both the widths
                // and the offsets, so a mixed-width format places every set where the vertex data has it.
                add(4 + set, (GLint)GlesTexCoord::Set_Size(fvf, set), GL_FLOAT, GL_FALSE,
                        GlesTexCoord::Set_Offset(fvf, set));
        }
        layout.Stride = GlesTexCoord::Stride(fvf);
        return true;
}
