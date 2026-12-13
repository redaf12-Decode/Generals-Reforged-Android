// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** GLES Trace Event Types and Common Definitions
**
** Stable field names for JSONL output.  Every event includes the common header fields
** plus type-specific payload.  Field names use snake_case for consistency.
*/

#pragma once

#ifndef GLESTRACETYPES_H
#define GLESTRACETYPES_H

#include <cstdint>
#include <string>
#include <vector>

// Forward declaration for session ID generation
struct GlesTraceSession;

// Include GLES types
#include "GlesApi.h"

/// Common header present in every trace event
struct GlesTraceEventHeader
{
    std::string session_id;        // UUID for this trace session
    uint64_t scene_id = 0;         // Dynamic scene identifier
    uint32_t scene_generation = 0; // Scene generation counter
    uint64_t frame_id = 0;         // Frame counter (PresentCount)
    uint64_t thread_id = 0;        // Thread ID (pthread_self hash)
    uint64_t timestamp_ns = 0;     // Monotonic nanoseconds since session start
    std::string event_type;        // Event type identifier

    GlesTraceEventHeader() = default;
    GlesTraceEventHeader(const GlesTraceSession *session, const char *type);
};

/// Generates a UUID v4 string
std::string GlesTrace_GenerateUUID();

/// Returns current monotonic timestamp in nanoseconds
uint64_t GlesTrace_NowNs();

/// Returns a hash of the current thread ID
uint64_t GlesTrace_ThreadIdHash();

/// Scene lifecycle event types
enum class GlesTraceSceneEventType
{
    CREATED,
    DESTROYED,
    LOAD_START,
    LOAD_END,
    TRANSITION_START,
    TRANSITION_END,
    ACTIVATED,
    DEACTIVATED
};

/// Scene event payload
struct GlesTraceSceneEvent
{
    GlesTraceEventHeader header;
    GlesTraceSceneEventType scene_event_type;
    std::string scene_name;              // Engine scene name, or "unknown"
    std::string scene_source;            // Map/file name if available
    std::string scene_identifier;        // Stable runtime ID if name unavailable
    bool name_unknown = false;           // True when scene_name is generated
    // Camera state
    float camera_position[3] = {0, 0, 0};
    float camera_orientation[4] = {0, 0, 0, 1}; // quaternion
    float view_matrix[16] = {};
    float proj_matrix[16] = {};
    // Viewport
    int viewport_x = 0, viewport_y = 0, viewport_w = 0, viewport_h = 0;
    int scissor_x = 0, scissor_y = 0, scissor_w = 0, scissor_h = 0;
    // Counters
    uint64_t draw_calls = 0;
    uint64_t clears = 0;
    uint64_t uploads = 0;
    uint64_t shader_binds = 0;
    uint64_t resource_binds = 0;
    // Errors
    uint32_t gl_errors = 0;
    uint32_t warnings = 0;
};

/// Frame event payload
struct GlesTraceFrameEvent
{
    GlesTraceEventHeader header;
    enum class Type { BEGIN, END } frame_type;
    double cpu_ms = 0.0;
    double swap_ms = 0.0;
    uint64_t draws_submitted = 0;
    uint64_t draws_completed = 0;
    uint64_t draws_rejected = 0;
    uint64_t clears = 0;
    uint64_t target_switches = 0;
    uint64_t program_switches = 0;
    uint64_t texture_binds = 0;
    uint64_t buffer_uploads = 0;
    uint64_t texture_uploads = 0;
    uint64_t bytes_uploaded = 0;
};

/// Render pass event payload
struct GlesTracePassEvent
{
    GlesTraceEventHeader header;
    enum class Type { BEGIN, END } pass_type;
    std::string pass_name;               // Dynamic pass name (e.g., "terrain_base", "shroud", "water")
    uint32_t pass_index = 0;             // Execution order in frame
    std::string program_key;             // Shader program key
    GLuint program_id = 0;               // GL program ID
    GLuint fbo_id = 0;                   // Bound framebuffer
    int fbo_width = 0, fbo_height = 0;
    // Input resources
    std::vector<GLuint> texture_bindings;    // Texture IDs per unit
    std::vector<GLuint> buffer_bindings;     // Buffer IDs
    // State snapshot
    bool depth_test = false;
    GLenum depth_func = 0;
    bool depth_write = false;
    bool stencil_test = false;
    GLenum stencil_func = 0;
    bool blend_enabled = false;
    GLenum blend_src = 0, blend_dst = 0;
    bool cull_enabled = false;
    GLenum cull_face = 0;
    GLenum front_face = 0;
    bool scissor_enabled = false;
    int scissor[4] = {0, 0, 0, 0};
    int viewport[4] = {0, 0, 0, 0};
    // Counters
    uint64_t draws = 0;
    uint64_t vertices = 0;
    uint64_t indices = 0;
    uint64_t primitives = 0;
    // Timing
    double cpu_ms = 0.0;
    double gpu_ms = 0.0; // If timer queries enabled
    // Errors
    uint32_t gl_errors = 0;
};

/// Draw call event payload (compact for DETAILED mode)
struct GlesTraceDrawEvent
{
    GlesTraceEventHeader header;
    uint32_t pass_index = 0;
    GLuint program_id = 0;
    std::string program_key;
    uint32_t fvf = 0;
    std::string vertex_layout_key;    // Layout signature
    GLenum primitive_type = 0;
    uint32_t vertex_count = 0;
    uint32_t index_count = 0;
    uint32_t primitive_count = 0;
    GLuint vertex_buffer = 0;
    GLuint index_buffer = 0;
    uint32_t vertex_offset = 0;
    uint32_t index_offset = 0;
    int base_vertex = 0;
    // Texture bindings (up to 16 units)
    GLuint texture_units[16] = {};
    // Render target
    GLuint fbo_id = 0;
    int viewport[4] = {0, 0, 0, 0};
    // Relevant state
    bool depth_test = false;
    GLenum depth_func = 0;
    bool depth_write = false;
    bool stencil_test = false;
    bool blend_enabled = false;
    bool cull_enabled = false;
    // Result
    enum class Result { SUBMITTED, REJECTED, SKIPPED, ERROR } result = Result::SUBMITTED;
    std::string refusal_reason;
    GLenum gl_error = 0;
};

/// Texture lifecycle event
struct GlesTraceTextureEvent
{
    GlesTraceEventHeader header;
    enum class Type { CREATE, UPLOAD, DELETE, BIND, UNBIND, REPLACE, CACHE_HIT, CACHE_MISS, INVALIDATE, UPLOAD_FAILED, MIP_INCOMPLETE, SAMPLER_BIND } type;
    GLuint gl_texture_id = 0;
    std::string engine_identity;      // Engine texture identity (address + lifetime)
    // Texture properties
    uint32_t width = 0, height = 0, depth = 1;
    uint32_t mip_levels = 1;
    bool is_array = false, is_cube = false;
    GLenum internal_format = 0;
    GLenum original_format = 0;
    GLenum upload_format = 0;
    GLenum upload_type = 0;
    bool compressed = false;
    uint32_t row_pitch = 0;
    uint32_t unpack_alignment = 4;
    // Upload info
    uint64_t upload_bytes = 0;
    bool upload_success = true;
    std::string upload_failure_reason;
    // Binding
    uint32_t texture_unit = 0xFFFFFFFF;
    GLenum min_filter = 0, mag_filter = 0, wrap_s = 0, wrap_t = 0;
    // Sampler state (for SAMPLER_BIND)
    GLint sampler_min_filter = 0, sampler_mag_filter = 0, sampler_wrap_s = 0, sampler_wrap_t = 0;
    GLint sampler_max_anisotropy = 1;
    GLfloat sampler_lod_bias = 0.0f;
    GLfloat sampler_min_lod = 0.0f;
    bool sampler_border = false;
    GLfloat sampler_border_color[4] = {0, 0, 0, 0};
    // Source
    std::string source_asset;         // Asset name/path if available
    // Fingerprint (optional, for important textures)
    std::string cpu_fingerprint;      // SHA256 of source data
};

/// Buffer lifecycle event
struct GlesTraceBufferEvent
{
    GlesTraceEventHeader header;
    enum class Type { CREATE, UPLOAD, SUB_UPLOAD, DELETE, BIND, UNBIND, REFERENCED, VALIDATION_FAILED } type;
    GLuint gl_buffer_id = 0;
    std::string engine_identity;
    GLenum target = 0; // GL_ARRAY_BUFFER or GL_ELEMENT_ARRAY_BUFFER
    uint64_t size_bytes = 0;
    GLenum usage = 0;
    uint32_t update_count = 0;
    // Vertex buffer specifics
    uint32_t fvf = 0;
    std::string vertex_layout_key;
    uint32_t stride = 0;
    // Index buffer specifics
    GLenum index_type = 0; // GL_UNSIGNED_SHORT or GL_UNSIGNED_INT
    uint32_t index_count = 0;
    // Draw binding
    uint32_t attribute_bindings = 0; // Bitmask of attribute locations
    // Validation
    bool range_valid = true;
    std::string validation_failure;
};

/// Shader/Program event
struct GlesTraceShaderEvent
{
    GlesTraceEventHeader header;
    enum class Type { 
        SOURCE_FINGERPRINT, COMPILE_START, COMPILE_RESULT, LINK_START, LINK_RESULT,
        PROGRAM_BIND, PROGRAM_UNBIND, UNIFORM_UPDATE, UNIFORM_SKIPPED, INVALID_LOCATION,
        SAMPLER_ASSIGN, FALLBACK_SELECTED, UNSUPPORTED_FEATURE, CACHE_HIT, CACHE_MISS
    } type;
    // Shader
    GLuint shader_id = 0;
    GLenum shader_type = 0; // GL_VERTEX_SHADER, GL_FRAGMENT_SHADER
    std::string source_fingerprint;   // SHA256 of GLSL source
    std::string variant_key;          // Key distinguishing variants
    std::string compiler_log;
    bool compile_success = true;
    // Program
    GLuint program_id = 0;
    std::string program_key;
    std::string engine_vertex_name;   // "fixed-function" or engine shader name
    std::string engine_pixel_name;
    std::string linker_log;
    bool link_success = true;
    // Attributes/Uniforms
    struct AttributeInfo { uint32_t location; uint32_t components; GLenum type; bool normalized; uint32_t offset; };
    std::vector<AttributeInfo> attributes;
    struct UniformInfo { std::string name; int32_t location; GLenum type; uint32_t count; };
    std::vector<UniformInfo> uniforms;
    struct SamplerInfo { std::string name; int32_t location; uint32_t unit; };
    std::vector<SamplerInfo> samplers;
    // Uniform update
    std::string uniform_name;
    int32_t uniform_location = -1;
    bool update_skipped = false;
    std::string skip_reason;
    // Fallback
    std::string fallback_reason;
    std::string fallback_program_key;
    // Unsupported feature detail
    std::string details;
};

/// Framebuffer/Render Target event
struct GlesTraceFramebufferEvent
{
    GlesTraceEventHeader header;
    enum class Type { CREATE, BIND, UNBIND, DELETE, COMPLETENESS_CHECK, RESIZE, ATTACHMENT_CHANGE, CLEAR, BLIT, RESOLVE } type;
    GLuint fbo_id = 0;
    // Attachments
    struct Attachment { GLenum point; GLuint texture; GLuint renderbuffer; GLenum format; uint32_t width; uint32_t height; };
    std::vector<Attachment> color_attachments;
    Attachment depth_attachment = {};
    Attachment stencil_attachment = {};
    // Completeness
    GLenum completeness_status = 0;
    bool is_complete = false;
    // Dimensions
    uint32_t width = 0, height = 0;
    // Clear values
    float clear_color[4] = {0, 0, 0, 1};
    float clear_depth = 1.0f;
    uint32_t clear_stencil = 0;
    // Viewport at change
    int viewport[4] = {0, 0, 0, 0};
    // Backbuffer vs FBO
    bool is_default_framebuffer = false;
    bool is_backbuffer_fbo = false;
};

/// GLES State change event (snapshot-based, not per-call)
struct GlesTraceStateEvent
{
    GlesTraceEventHeader header;
    enum class Type { SNAPSHOT, DEPTH_TEST, STENCIL_TEST, BLEND, CULL, SCISSOR, VIEWPORT, COLOR_MASK, POLYGON_OFFSET, TEXTURE_BINDING, FRAMEBUFFER_BINDING, PROGRAM_BINDING, VERTEX_ATTRIB } type;
    // Depth
    bool depth_test = false;
    GLenum depth_func = 0;
    bool depth_write = false;
    // Stencil
    bool stencil_test = false;
    GLenum stencil_func = 0;
    GLint stencil_ref = 0;
    GLuint stencil_val_mask = 0, stencil_wr_mask = 0;
    GLenum stencil_fail = 0, stencil_zfail = 0, stencil_pass = 0;
    // Two-sided
    bool stencil_two_sided = false;
    GLenum back_stencil_func = 0;
    GLint back_stencil_ref = 0;
    GLuint back_stencil_val_mask = 0, back_stencil_wr_mask = 0;
    GLenum back_stencil_fail = 0, back_stencil_zfail = 0, back_stencil_pass = 0;
    // Blend
    bool blend_enabled = false;
    GLenum blend_src = 0, blend_dst = 0;
    GLenum blend_src_alpha = 0, blend_dst_alpha = 0;
    GLenum blend_eq = 0, blend_alpha_eq = 0;
    float blend_color[4] = {0, 0, 0, 0};
    // Cull
    bool cull_enabled = false;
    GLenum cull_face = 0;
    GLenum front_face_winding = 0;
    // Scissor
    bool scissor_enabled = false;
    int scissor[4] = {0, 0, 0, 0};
    // Viewport
    int viewport[4] = {0, 0, 0, 0};
    // Color mask
    bool color_mask[4] = {true, true, true, true};
    // Polygon offset
    bool polygon_offset = false;
    float offset_factor = 0, offset_units = 0;
    // Texture bindings (summary)
    uint32_t active_texture_count = 0;
    // Program
    GLuint program = 0;
    // Vertex attributes (summary)
    uint32_t enabled_attributes = 0;
};

/// Error/Anomaly event
struct GlesTraceErrorEvent
{
    GlesTraceEventHeader header;
    enum class Severity { INFO, WARNING, ERROR, CRITICAL } severity;
    std::string rule_id;              // e.g., "TERRAIN_NO_DRAW", "FBO_INCOMPLETE"
    std::string anomaly_category;     // e.g., "terrain", "resource", "framebuffer", "shader", "draw"
    uint32_t pass_index = 0;
    std::vector<uint64_t> event_ids;  // Related event IDs (draw IDs, texture IDs, etc.)
    std::string observed_values;      // JSON string of observed values
    std::string expected_condition;   // Human-readable expected condition
    std::string confidence;           // "high", "medium", "low", "unknown"
    std::string details;              // Free-form details
};

/// Terrain-specific forensic event
struct GlesTraceTerrainEvent
{
    GlesTraceEventHeader header;
    enum class Type {
        MAP_INFO, TILE_WINDOW, TILE_VISIBILITY, TILE_GEOMETRY, ATLAS_INFO,
        ATLAS_UPLOAD, SHADER_SELECT, TEXTURE_BINDINGS, DRAW_SUBMITTED,
        DRAW_REJECTED, DRAW_CULLED, READBACK_SAMPLE
    } type;
    // Map info
    uint32_t map_width = 0, map_height = 0;
    uint32_t tile_size = 32;
    // Visible tile window
    int32_t min_tile_x = 0, min_tile_y = 0, max_tile_x = 0, max_tile_y = 0;
    uint32_t visible_tiles = 0, culled_tiles = 0;
    // Sampled tile
    int32_t tile_x = 0, tile_y = 0;
    uint32_t tile_vertex_count = 0, tile_index_count = 0;
    float tile_uv_min[2] = {0, 0}, tile_uv_max[2] = {1, 1};
    // Atlas
    uint32_t atlas_width = 0, atlas_height = 0;
    GLenum atlas_format = 0;
    uint32_t atlas_tiles = 0;
    std::string atlas_fingerprint;
    // Texture bindings for terrain
    GLuint base_texture = 0, detail_texture = 0, lightmap_texture = 0, shroud_texture = 0;
    // Shader
    GLuint terrain_program = 0;
    std::string terrain_program_key;
    // Draw result
    enum class DrawResult { SUBMITTED, REJECTED, CULLED, NO_SHADER, NO_TEXTURE, INVALID_FBO } draw_result = DrawResult::SUBMITTED;
    std::string rejection_reason;
    // FBO state
    GLuint fbo_id = 0;
    bool fbo_has_depth = false, fbo_has_stencil = false;
    // Readback (when enabled)
    std::vector<uint8_t> readback_data;
    uint32_t readback_width = 0, readback_height = 0;
    GLenum readback_format = 0;
    std::string readback_stage;       // "after_upload", "after_draw", "after_present"
};

/// Session summary event (written at end)
struct GlesTraceSessionSummary
{
    GlesTraceEventHeader header;
    uint64_t total_frames = 0;
    uint64_t total_draws = 0;
    uint64_t total_scenes = 0;
    uint64_t total_passes = 0;
    uint64_t total_textures = 0;
    uint64_t total_buffers = 0;
    uint64_t total_programs = 0;
    uint64_t total_fbos = 0;
    uint64_t total_errors = 0;
    uint64_t total_anomalies = 0;
    double total_cpu_ms = 0.0;
    double total_swap_ms = 0.0;
    double avg_frame_ms = 0.0;
    // By category
    uint64_t terrain_draws = 0;
    uint64_t model_draws = 0;
    uint64_t water_draws = 0;
    uint64_t shadow_draws = 0;
    uint64_t ui_draws = 0;
    // Resource churn
    uint64_t texture_creates = 0, texture_deletes = 0;
    uint64_t buffer_creates = 0, buffer_deletes = 0;
    uint64_t program_builds = 0, program_refusals = 0;
    uint64_t fbo_creates = 0, fbo_failures = 0;
    // Anomaly breakdown
    uint32_t anomalies_by_severity[4] = {0, 0, 0, 0}; // INFO, WARNING, ERROR, CRITICAL
    std::string top_anomaly_rules[10]; // Most frequent rule_ids
    // Device info
    std::string gles_vendor, gles_renderer, gles_version, gles_sl_version;
    int gles_major = 0, gles_minor = 0;
    int depth_bits = 0, stencil_bits = 0;
    std::string egl_config;
};

#endif // GLESTRACETYPES_H