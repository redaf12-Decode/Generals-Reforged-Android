/*
**	Copyright 2026 İlyas Akın
**	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "sdl3shadercompile.h"

#include <SDL3/SDL.h>
#ifndef ZH_RENDERER_GLES_ONLY
#include <SDL3_shadercross/SDL_shadercross.h>
#endif
#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>
#include <spirv_cross_c.h>

#include <stdio.h>
#include <string.h>

#include <mutex>

namespace {

// glslang wants one process-wide initialisation and does not say what a second does.
std::once_flag glslang_ready;

#ifndef ZH_RENDERER_GLES_ONLY
// shadercross is the SDL_GPU path's SPIR-V-to-MSL front end, not the GLES path's.  Keeping it out
// of a GLES compilation lets gles_backend link the HLSL compiler without any SDL_GPU object.
std::once_flag shadercross_ready;
bool shadercross_ok = false;

void start_shadercross()
{
	std::call_once(shadercross_ready, []() { shadercross_ok = SDL_ShaderCross_Init(); });
}

SDL_ShaderCross_SPIRV_Info spirv_info(const std::vector<unsigned char> & spirv, SDL3_ShaderStage stage)
{
	SDL_ShaderCross_SPIRV_Info info;
	SDL_zero(info);
	info.bytecode = spirv.empty() ? NULL : &spirv[0];
	info.bytecode_size = spirv.size();
	info.entrypoint = "main";
	info.shader_stage = stage == SDL3_ShaderStage::Compute ? SDL_SHADERCROSS_SHADERSTAGE_COMPUTE
		: stage == SDL3_ShaderStage::Vertex ? SDL_SHADERCROSS_SHADERSTAGE_VERTEX : SDL_SHADERCROSS_SHADERSTAGE_FRAGMENT;
	return info;
}
#endif

} // namespace

// The one place the HLSL front end is named (see the header).  glslang's defaults are what the
// D-spike measured all 49 of the game's programs through: Vulkan 1.0, SPIR-V 1.0, default limits.
bool SDL3_Compile_HLSL_To_SPIRV(const std::string & hlsl, bool vertex_stage, std::vector<unsigned char> & spirv,
	std::string & log)
{
	return SDL3_Compile_HLSL_To_SPIRV(hlsl, vertex_stage ? SDL3_ShaderStage::Vertex : SDL3_ShaderStage::Fragment, spirv, log);
}

bool SDL3_Compile_HLSL_To_SPIRV(const std::string & hlsl, SDL3_ShaderStage shader_stage, std::vector<unsigned char> & spirv,
	std::string & log)
{
	std::call_once(glslang_ready, []() { glslang_initialize_process(); });
	spirv.clear();
	log.clear();

	const glslang_stage_t stage = shader_stage == SDL3_ShaderStage::Compute ? GLSLANG_STAGE_COMPUTE
		: shader_stage == SDL3_ShaderStage::Vertex ? GLSLANG_STAGE_VERTEX : GLSLANG_STAGE_FRAGMENT;
	glslang_input_t input;
	memset(&input, 0, sizeof(input));
	input.language = GLSLANG_SOURCE_HLSL;
	input.stage = stage;
	input.client = GLSLANG_CLIENT_VULKAN;
	input.client_version = GLSLANG_TARGET_VULKAN_1_0;
	input.target_language = GLSLANG_TARGET_SPV;
	input.target_language_version = GLSLANG_TARGET_SPV_1_0;
	input.code = hlsl.c_str();
	input.default_version = 100;
	input.default_profile = GLSLANG_NO_PROFILE;
	input.messages = GLSLANG_MSG_READ_HLSL_BIT;
	input.resource = glslang_default_resource();

	glslang_shader_t * shader = glslang_shader_create(&input);
	glslang_shader_set_entry_point(shader, "main");
	bool ok = glslang_shader_preprocess(shader, &input) && glslang_shader_parse(shader, &input);
	if (!ok) {
		log = glslang_shader_get_info_log(shader);
		glslang_shader_delete(shader);
		return false;
	}

	glslang_program_t * program = glslang_program_create();
	glslang_program_add_shader(program, shader);
	ok = glslang_program_link(program, GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT | GLSLANG_MSG_READ_HLSL_BIT);
	if (ok) {
		glslang_program_SPIRV_generate(program, stage);
		const size_t words = glslang_program_SPIRV_get_size(program);
		const unsigned char * bytes = reinterpret_cast<const unsigned char *>(glslang_program_SPIRV_get_ptr(program));
		spirv.assign(bytes, bytes + words * 4);
		const char * messages = glslang_program_SPIRV_get_messages(program);
		if (messages != NULL) log = messages;
		ok = !spirv.empty();
	}
	else {
		log = glslang_program_get_info_log(program);
	}
	glslang_program_delete(program);
	glslang_shader_delete(shader);
	return ok;
}

#ifndef ZH_RENDERER_GLES_ONLY
bool SDL3_Translate_SPIRV_To_MSL(const std::vector<unsigned char> & spirv, bool vertex_stage, std::string & msl,
	std::string & log)
{
	return SDL3_Translate_SPIRV_To_MSL(spirv, vertex_stage ? SDL3_ShaderStage::Vertex : SDL3_ShaderStage::Fragment, msl, log);
}

bool SDL3_Translate_SPIRV_To_MSL(const std::vector<unsigned char> & spirv, SDL3_ShaderStage shader_stage, std::string & msl,
	std::string & log)
{
	start_shadercross();
	msl.clear();
	log.clear();
	if (!shadercross_ok) {
		log = SDL_GetError();
		return false;
	}
	const SDL_ShaderCross_SPIRV_Info info = spirv_info(spirv, shader_stage);
	char * text = static_cast<char *>(SDL_ShaderCross_TranspileMSLFromSPIRV(&info));
	if (text == NULL) {
		log = SDL_GetError();
		return false;
	}
	msl = text;
	SDL_free(text);
	return true;
}
#endif

#ifndef ZH_RENDERER_GLES_ONLY
void SDL3_Shader_Slots(const std::vector<unsigned char> & spirv, bool vertex_stage, unsigned & samplers,
	unsigned & uniform_buffers)
{
	// SDL's sets: a vertex program's textures in 0 and constant buffers in 1, a pixel program's in 2
	// and 3 (SDL_CreateGPUShader).  Read straight from the OpDecorate instructions: the reflection
	// SDL_shadercross offers counts what is used, and the count is what SDL cannot take.
	const unsigned texture_set = vertex_stage ? 0 : 2;
	const unsigned uniform_set = vertex_stage ? 1 : 3;
	const size_t words = spirv.size() / 4;
	std::vector<unsigned> set_of(0), binding_of(0);
	const unsigned char * bytes = spirv.empty() ? NULL : &spirv[0];
	unsigned id_bound = words > 3 ? (unsigned)(bytes[12] | (bytes[13] << 8) | (bytes[14] << 16) | ((unsigned)bytes[15] << 24)) : 0;
	set_of.assign(id_bound, ~0u);
	binding_of.assign(id_bound, ~0u);
	for (size_t at = 5; at < words;) {
		const unsigned char * w = bytes + at * 4;
		const unsigned word = w[0] | (w[1] << 8) | (w[2] << 16) | ((unsigned)w[3] << 24);
		const unsigned opcode = word & 0xffff, length = word >> 16;
		if (length == 0) break;
		if (opcode == 71 && length >= 4 && at + 3 < words) {	// OpDecorate target decoration value
			const unsigned char * a = bytes + (at + 1) * 4;
			const unsigned char * b = bytes + (at + 2) * 4;
			const unsigned char * c = bytes + (at + 3) * 4;
			const unsigned target = a[0] | (a[1] << 8) | (a[2] << 16) | ((unsigned)a[3] << 24);
			const unsigned decoration = b[0] | (b[1] << 8) | (b[2] << 16) | ((unsigned)b[3] << 24);
			const unsigned value = c[0] | (c[1] << 8) | (c[2] << 16) | ((unsigned)c[3] << 24);
			if (target < id_bound && decoration == 34) set_of[target] = value;		// DescriptorSet
			if (target < id_bound && decoration == 33) binding_of[target] = value;	// Binding
		}
		at += length;
	}
	samplers = 0;
	uniform_buffers = 0;
	for (unsigned id = 0; id < id_bound; ++id) {
		if (binding_of[id] == ~0u) continue;
		if (set_of[id] == texture_set && binding_of[id] + 1 > samplers) samplers = binding_of[id] + 1;
		if (set_of[id] == uniform_set && binding_of[id] + 1 > uniform_buffers) uniform_buffers = binding_of[id] + 1;
	}
}
#endif

#ifndef ZH_RENDERER_GLES_ONLY
SDL_GPUShader * SDL3_Create_Shader(SDL_GPUDevice * device, const std::vector<unsigned char> & spirv,
	bool vertex_stage, std::string & log)
{
	start_shadercross();
	log.clear();
	if (!shadercross_ok) {
		log = SDL_GetError();
		return NULL;
	}
	const SDL_ShaderCross_SPIRV_Info info = spirv_info(spirv, vertex_stage ? SDL3_ShaderStage::Vertex : SDL3_ShaderStage::Fragment);
	SDL_ShaderCross_GraphicsShaderResourceInfo resources;
	SDL_zero(resources);
	SDL3_Shader_Slots(spirv, vertex_stage, resources.num_samplers, resources.num_uniform_buffers);
	// shadercross leaves an error from its start-up (it looks for libraries it may not need) where a
	// later failure that sets none would report it.  Cleared, so a refusal says its own reason.
	SDL_ClearError();
	SDL_GPUShader *shader = NULL;
	if (SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_MSL) {
		// shadercross re-reflects MSL and ignores the supplied binding counts. In
		// particular, Load-only textures have no sampler variables, so SDL binds
		// none of their images. Use our actual slot extents for Metal as on Vulkan.
		std::string msl;
		if (!SDL3_Translate_SPIRV_To_MSL(spirv, vertex_stage, msl, log)) return NULL;
		// Match the engine FP contract: physical water must be identical across shader variants.
		msl = "#pragma clang fp contract(off) reassociate(off)\n"+msl;
		SDL_GPUShaderCreateInfo create = {};
		create.code = (const Uint8 *)msl.c_str(); create.code_size = msl.size()+1;
		// All input entry points here are main, cleansed by SPIRV-Cross to main0.
		create.entrypoint = "main0"; create.format = SDL_GPU_SHADERFORMAT_MSL;
		create.stage = vertex_stage ? SDL_GPU_SHADERSTAGE_VERTEX : SDL_GPU_SHADERSTAGE_FRAGMENT;
		create.num_samplers = resources.num_samplers;
		create.num_uniform_buffers = resources.num_uniform_buffers;
		shader = SDL_CreateGPUShader(device, &create);
	} else {
		shader = SDL_ShaderCross_CompileGraphicsShaderFromSPIRV(device, &info, &resources, 0);
	}
	if (shader == NULL) {
		log = SDL_GetError();
		if (log.empty()) log = "refused, and neither SDL nor SDL_shadercross said why";
	}
	return shader;
}
#endif

// SPIR-V -> GLSL ES 3.10 for the GLES backend, through SPIRV-Cross's GLSL backend directly.  SDL's
// shadercross has no GLSL entry point, so this is the one place the C API is named; the text it
// returns is GLSL the driver compiles, never SPIR-V handed to the driver.
namespace {
/// SPIRV-Cross's C API reports through the context, not a return value; it returns NULL when the
/// last call did not log anything.
std::string spvc_last_error(spvc_context context)
{
        const char *text = spvc_context_get_last_error_string(context);
        return text != nullptr ? std::string(text) : std::string();
}
} // namespace

bool SDL3_Translate_SPIRV_To_GLSL_ES(const std::vector<unsigned char> & spirv, bool vertex_stage, std::string & glsl,
        std::string & log)
{
        glsl.clear();
        log.clear();
        if (spirv.empty() || (spirv.size() % 4) != 0) {
                log = "the SPIR-V module is empty or not a whole number of words";
                return false;
        }
        spvc_context context = nullptr;
        if (spvc_context_create(&context) != SPVC_SUCCESS) {
                log = "spvc_context_create failed";
                return false;
        }
        spvc_parsed_ir ir = nullptr;
        if (spvc_context_parse_spirv(context, reinterpret_cast<const SpvId *>(spirv.data()),
                        spirv.size() / 4, &ir) != SPVC_SUCCESS) {
                log = spvc_last_error(context);
                if (log.empty()) log = "spvc_context_parse_spirv failed";
                spvc_context_destroy(context);
                return false;
        }
        spvc_compiler compiler = nullptr;
        if (spvc_context_create_compiler(context, SPVC_BACKEND_GLSL, ir, SPVC_CAPTURE_MODE_TAKE_OWNERSHIP,
                        &compiler) != SPVC_SUCCESS) {
                log = spvc_last_error(context);
                if (log.empty()) log = "spvc_context_create_compiler failed";
                spvc_context_destroy(context);
                return false;
        }
        spvc_compiler_options options = nullptr;
        spvc_compiler_create_compiler_options(compiler, &options);
        spvc_compiler_options_set_uint(options, SPVC_COMPILER_OPTION_GLSL_VERSION, 310);
        spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_ES, SPVC_TRUE);
        // SPIRV-Cross otherwise writes "precision mediump float" for a fragment program, and a
        // mediump interpolant or intermediate is 10-bit on the mobile parts this targets.  The
        // engine's pixel arithmetic was authored for D3D9's 24-bit minimum, so keep the default at
        // highp; explicit lower precision in the source still wins.
        spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_ES_DEFAULT_FLOAT_PRECISION_HIGHP, SPVC_TRUE);
        spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_ES_DEFAULT_INT_PRECISION_HIGHP, SPVC_TRUE);
        // No Vulkan-specific layout qualifiers: GLSL ES 3.10 has no binding decorations, and the
        // device binds blocks and samplers by name.
        spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_VULKAN_SEMANTICS, SPVC_FALSE);
        // D3D9's projection and the engine's HLSL write clip z in [0,1]; GLSL clips and maps depth
        // over [-1,1].  SPIRV-Cross's fixup inserts "gl_Position.z = 2*z - w" in the vertex stage,
        // so engine shaders and the fixed-function generator share one depth convention.
        if (vertex_stage) {
                spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_FIXUP_DEPTH_CONVENTION, SPVC_TRUE);
        }
        spvc_compiler_install_compiler_options(compiler, options);
        // Separate images and samplers are combined into sampler2D uniforms, which is what GLES
        // binds.
        spvc_compiler_build_combined_image_samplers(compiler);
        // The C API leaves each combined sampler it just made unnamed, so SPIRV-Cross writes it as
        // "_<id>" (the terrain program's two samplers came out as _129 and _131).  The device binds
        // a sampler to its stage by the number its name ends in, and "_129" names no stage: every
        // engine pixel program then read unit 0 for all of its stages, which on the device is the
        // black, unbound unit or whatever the previous draw left there - the black, smeared ground.
        // Name them as the spirv-cross tool does (SPIRV_Cross_Combined<Image><Sampler>); the host
        // shader tests run that tool, which is why they passed while the device drew black.
        const spvc_combined_image_sampler * combined = nullptr;
        size_t combined_count = 0;
        if (spvc_compiler_get_combined_image_samplers(compiler, &combined, &combined_count) == SPVC_SUCCESS) {
                for (size_t index = 0; index < combined_count; ++index) {
                        const char * image = spvc_compiler_get_name(compiler, combined[index].image_id);
                        const char * sampler = spvc_compiler_get_name(compiler, combined[index].sampler_id);
                        std::string name = "SPIRV_Cross_Combined";
                        if (image != nullptr && image[0] != '\0') {
                                name += image;
                                name += sampler != nullptr ? sampler : "";
                        } else {
                                // A stripped image name: the register it was declared at is the stage.
                                char stage[32];
                                snprintf(stage, sizeof(stage), "Texture%u", spvc_compiler_get_decoration(compiler,
                                        combined[index].image_id, SpvDecorationBinding));
                                name += stage;
                        }
                        spvc_compiler_set_name(compiler, combined[index].combined_id, name.c_str());
                }
        }
        const char * source = nullptr;
        if (spvc_compiler_compile(compiler, &source) != SPVC_SUCCESS || source == nullptr) {
                log = spvc_last_error(context);
                if (log.empty()) log = "spvc_compiler_compile failed";
                spvc_context_destroy(context);
                return false;
        }
        glsl = source;
        spvc_context_destroy(context);
        return true;
}
