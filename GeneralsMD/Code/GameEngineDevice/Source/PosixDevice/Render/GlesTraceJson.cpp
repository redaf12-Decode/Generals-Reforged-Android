// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#include "GlesTraceJson.h"

#include <cctype>
#include <sstream>
#include <iomanip>

namespace GlesTraceJson
{

std::string EscapeJson(const std::string &input)
{
    std::ostringstream oss;
    for (char c : input) {
        switch (c) {
            case '"':  oss << "\\\""; break;
            case '\\': oss << "\\\\"; break;
            case '\b': oss << "\\b"; break;
            case '\f': oss << "\\f"; break;
            case '\n': oss << "\\n"; break;
            case '\r': oss << "\\r"; break;
            case '\t': oss << "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    oss << "\\u" << std::hex << std::setw(4) << std::setfill('0') << (int)c;
                } else {
                    oss << c;
                }
        }
    }
    return oss.str();
}

void WriteObjectStart(std::ostream &os)
{
    os << '{';
}

void WriteObjectEnd(std::ostream &os)
{
    os << '}';
}

void WriteString(std::ostream &os, const char *key, const std::string &value, bool first)
{
    if (!first) os << ',';
    os << '"' << key << "\":\"" << EscapeJson(value) << '"';
}

void WriteBool(std::ostream &os, const char *key, bool value, bool first)
{
    if (!first) os << ',';
    os << '"' << key << "\":" << (value ? "true" : "false");
}

void WriteStringArray(std::ostream &os, const char *key, const std::vector<std::string> &values, bool first)
{
    if (!first) os << ',';
    os << '"' << key << "\":[";
    for (size_t i = 0; i < values.size(); ++i) {
        if (i > 0) os << ',';
        os << '"' << EscapeJson(values[i]) << '"';
    }
    os << ']';
}

void WriteUint64Array(std::ostream &os, const char *key, const std::vector<uint64_t> &values, bool first)
{
    if (!first) os << ',';
    os << '"' << key << "\":[";
    for (size_t i = 0; i < values.size(); ++i) {
        if (i > 0) os << ',';
        os << values[i];
    }
    os << ']';
}

void WriteOptionalString(std::ostream &os, const char *key, const std::string &value, bool first)
{
    if (value.empty()) return;
    WriteString(os, key, value, first);
}

void WriteHeader(std::ostream &os, const GlesTraceEventHeader &header)
{
    bool first = true;
    WriteString(os, "session_id", header.session_id, first); first = false;
    WriteNumber(os, "scene_id", header.scene_id, first); first = false;
    WriteNumber(os, "scene_generation", header.scene_generation, first); first = false;
    WriteNumber(os, "frame_id", header.frame_id, first); first = false;
    WriteNumber(os, "thread_id", header.thread_id, first); first = false;
    WriteNumber(os, "timestamp_ns", header.timestamp_ns, first); first = false;
    WriteString(os, "event_type", header.event_type, first); first = false;
}

std::string ToJson(const GlesTraceSceneEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "scene_event_type", [&](){
        switch (event.scene_event_type) {
            case GlesTraceSceneEventType::CREATED: return "created";
            case GlesTraceSceneEventType::DESTROYED: return "destroyed";
            case GlesTraceSceneEventType::LOAD_START: return "load_start";
            case GlesTraceSceneEventType::LOAD_END: return "load_end";
            case GlesTraceSceneEventType::TRANSITION_START: return "transition_start";
            case GlesTraceSceneEventType::TRANSITION_END: return "transition_end";
            case GlesTraceSceneEventType::ACTIVATED: return "activated";
            case GlesTraceSceneEventType::DEACTIVATED: return "deactivated";
        }
        return "unknown";
    }(), false);
    WriteOptionalString(os, "scene_name", event.scene_name, false);
    WriteOptionalString(os, "scene_source", event.scene_source, false);
    WriteOptionalString(os, "scene_identifier", event.scene_identifier, false);
    WriteBool(os, "name_unknown", event.name_unknown, false);
    WriteArray(os, "camera_position", event.camera_position, 3, false);
    WriteArray(os, "camera_orientation", event.camera_orientation, 4, false);
    WriteArray(os, "view_matrix", event.view_matrix, 16, false);
    WriteArray(os, "proj_matrix", event.proj_matrix, 16, false);
    WriteNumber(os, "viewport_x", event.viewport_x, false);
    WriteNumber(os, "viewport_y", event.viewport_y, false);
    WriteNumber(os, "viewport_w", event.viewport_w, false);
    WriteNumber(os, "viewport_h", event.viewport_h, false);
    WriteNumber(os, "scissor_x", event.scissor_x, false);
    WriteNumber(os, "scissor_y", event.scissor_y, false);
    WriteNumber(os, "scissor_w", event.scissor_w, false);
    WriteNumber(os, "scissor_h", event.scissor_h, false);
    WriteNumber(os, "draw_calls", event.draw_calls, false);
    WriteNumber(os, "clears", event.clears, false);
    WriteNumber(os, "uploads", event.uploads, false);
    WriteNumber(os, "shader_binds", event.shader_binds, false);
    WriteNumber(os, "resource_binds", event.resource_binds, false);
    WriteNumber(os, "gl_errors", event.gl_errors, false);
    WriteNumber(os, "warnings", event.warnings, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTraceFrameEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "frame_type", event.frame_type == GlesTraceFrameEvent::Type::BEGIN ? "begin" : "end", false);
    WriteNumber(os, "cpu_ms", event.cpu_ms, false);
    WriteNumber(os, "swap_ms", event.swap_ms, false);
    WriteNumber(os, "draws_submitted", event.draws_submitted, false);
    WriteNumber(os, "draws_completed", event.draws_completed, false);
    WriteNumber(os, "draws_rejected", event.draws_rejected, false);
    WriteNumber(os, "clears", event.clears, false);
    WriteNumber(os, "target_switches", event.target_switches, false);
    WriteNumber(os, "program_switches", event.program_switches, false);
    WriteNumber(os, "texture_binds", event.texture_binds, false);
    WriteNumber(os, "buffer_uploads", event.buffer_uploads, false);
    WriteNumber(os, "texture_uploads", event.texture_uploads, false);
    WriteNumber(os, "bytes_uploaded", event.bytes_uploaded, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTracePassEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "pass_type", event.pass_type == GlesTracePassEvent::Type::BEGIN ? "begin" : "end", false);
    WriteOptionalString(os, "pass_name", event.pass_name, false);
    WriteNumber(os, "pass_index", event.pass_index, false);
    WriteOptionalString(os, "program_key", event.program_key, false);
    WriteNumber(os, "program_id", event.program_id, false);
    WriteNumber(os, "fbo_id", event.fbo_id, false);
    WriteNumber(os, "fbo_width", event.fbo_width, false);
    WriteNumber(os, "fbo_height", event.fbo_height, false);
    WriteArray(os, "texture_bindings", event.texture_bindings.data(), event.texture_bindings.size(), false);
    WriteArray(os, "buffer_bindings", event.buffer_bindings.data(), event.buffer_bindings.size(), false);
    WriteBool(os, "depth_test", event.depth_test, false);
    WriteOptionalNumber(os, "depth_func", event.depth_func, false, false);
    WriteBool(os, "depth_write", event.depth_write, false);
    WriteBool(os, "stencil_test", event.stencil_test, false);
    WriteOptionalNumber(os, "stencil_func", event.stencil_func, false, false);
    WriteBool(os, "blend_enabled", event.blend_enabled, false);
    WriteOptionalNumber(os, "blend_src", event.blend_src, false, false);
    WriteOptionalNumber(os, "blend_dst", event.blend_dst, false, false);
    WriteBool(os, "cull_enabled", event.cull_enabled, false);
    WriteOptionalNumber(os, "cull_face", event.cull_face, false, false);
    WriteOptionalNumber(os, "front_face", event.front_face, false, false);
    WriteBool(os, "scissor_enabled", event.scissor_enabled, false);
    WriteArray(os, "scissor", event.scissor, 4, false);
    WriteArray(os, "viewport", event.viewport, 4, false);
    WriteNumber(os, "draws", event.draws, false);
    WriteNumber(os, "vertices", event.vertices, false);
    WriteNumber(os, "indices", event.indices, false);
    WriteNumber(os, "primitives", event.primitives, false);
    WriteNumber(os, "cpu_ms", event.cpu_ms, false);
    WriteNumber(os, "gpu_ms", event.gpu_ms, false);
    WriteNumber(os, "gl_errors", event.gl_errors, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTraceDrawEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteNumber(os, "pass_index", event.pass_index, false);
    WriteNumber(os, "program_id", event.program_id, false);
    WriteOptionalString(os, "program_key", event.program_key, false);
    WriteNumber(os, "fvf", event.fvf, false);
    WriteOptionalString(os, "vertex_layout_key", event.vertex_layout_key, false);
    WriteOptionalNumber(os, "primitive_type", event.primitive_type, false, false);
    WriteNumber(os, "vertex_count", event.vertex_count, false);
    WriteNumber(os, "index_count", event.index_count, false);
    WriteNumber(os, "primitive_count", event.primitive_count, false);
    WriteNumber(os, "vertex_buffer", event.vertex_buffer, false);
    WriteNumber(os, "index_buffer", event.index_buffer, false);
    WriteNumber(os, "vertex_offset", event.vertex_offset, false);
    WriteNumber(os, "index_offset", event.index_offset, false);
    WriteNumber(os, "base_vertex", event.base_vertex, false);
    WriteArray(os, "texture_units", event.texture_units, 16, false);
    WriteNumber(os, "fbo_id", event.fbo_id, false);
    WriteArray(os, "viewport", event.viewport, 4, false);
    WriteBool(os, "depth_test", event.depth_test, false);
    WriteOptionalNumber(os, "depth_func", event.depth_func, false, false);
    WriteBool(os, "depth_write", event.depth_write, false);
    WriteBool(os, "stencil_test", event.stencil_test, false);
    WriteBool(os, "blend_enabled", event.blend_enabled, false);
    WriteBool(os, "cull_enabled", event.cull_enabled, false);
    WriteString(os, "result", [&](){
        switch (event.result) {
            case GlesTraceDrawEvent::Result::SUBMITTED: return "submitted";
            case GlesTraceDrawEvent::Result::REJECTED: return "rejected";
            case GlesTraceDrawEvent::Result::SKIPPED: return "skipped";
            case GlesTraceDrawEvent::Result::ERROR: return "error";
        }
        return "unknown";
    }(), false);
    WriteOptionalString(os, "refusal_reason", event.refusal_reason, false);
    WriteOptionalNumber(os, "gl_error", event.gl_error, false, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTraceTextureEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "type", [&](){
        switch (event.type) {
            case GlesTraceTextureEvent::Type::CREATE: return "create";
            case GlesTraceTextureEvent::Type::UPLOAD: return "upload";
            case GlesTraceTextureEvent::Type::DELETE: return "delete";
            case GlesTraceTextureEvent::Type::BIND: return "bind";
            case GlesTraceTextureEvent::Type::UNBIND: return "unbind";
            case GlesTraceTextureEvent::Type::REPLACE: return "replace";
            case GlesTraceTextureEvent::Type::CACHE_HIT: return "cache_hit";
            case GlesTraceTextureEvent::Type::CACHE_MISS: return "cache_miss";
            case GlesTraceTextureEvent::Type::INVALIDATE: return "invalidate";
            case GlesTraceTextureEvent::Type::UPLOAD_FAILED: return "upload_failed";
            case GlesTraceTextureEvent::Type::MIP_INCOMPLETE: return "mip_incomplete";
            case GlesTraceTextureEvent::Type::SAMPLER_BIND: return "sampler_bind";
        }
        return "unknown";
    }(), false);
    WriteNumber(os, "gl_texture_id", event.gl_texture_id, false);
    WriteOptionalString(os, "engine_identity", event.engine_identity, false);
    WriteNumber(os, "width", event.width, false);
    WriteNumber(os, "height", event.height, false);
    WriteNumber(os, "depth", event.depth, false);
    WriteNumber(os, "mip_levels", event.mip_levels, false);
    WriteBool(os, "is_array", event.is_array, false);
    WriteBool(os, "is_cube", event.is_cube, false);
    WriteOptionalNumber(os, "internal_format", event.internal_format, false, false);
    WriteOptionalNumber(os, "original_format", event.original_format, false, false);
    WriteOptionalNumber(os, "upload_format", event.upload_format, false, false);
    WriteOptionalNumber(os, "upload_type", event.upload_type, false, false);
    WriteBool(os, "compressed", event.compressed, false);
    WriteNumber(os, "row_pitch", event.row_pitch, false);
    WriteNumber(os, "unpack_alignment", event.unpack_alignment, false);
    WriteNumber(os, "upload_bytes", event.upload_bytes, false);
    WriteBool(os, "upload_success", event.upload_success, false);
    WriteOptionalString(os, "upload_failure_reason", event.upload_failure_reason, false);
    WriteOptionalNumber(os, "texture_unit", event.texture_unit, false, true);
    WriteOptionalNumber(os, "min_filter", event.min_filter, false, false);
    WriteOptionalNumber(os, "mag_filter", event.mag_filter, false, false);
    WriteOptionalNumber(os, "wrap_s", event.wrap_s, false, false);
    WriteOptionalNumber(os, "wrap_t", event.wrap_t, false, false);
    WriteOptionalString(os, "source_asset", event.source_asset, false);
    WriteOptionalString(os, "cpu_fingerprint", event.cpu_fingerprint, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTraceBufferEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "type", [&](){
        switch (event.type) {
            case GlesTraceBufferEvent::Type::CREATE: return "create";
            case GlesTraceBufferEvent::Type::UPLOAD: return "upload";
            case GlesTraceBufferEvent::Type::SUB_UPLOAD: return "sub_upload";
            case GlesTraceBufferEvent::Type::DELETE: return "delete";
            case GlesTraceBufferEvent::Type::BIND: return "bind";
            case GlesTraceBufferEvent::Type::UNBIND: return "unbind";
            case GlesTraceBufferEvent::Type::REFERENCED: return "referenced";
            case GlesTraceBufferEvent::Type::VALIDATION_FAILED: return "validation_failed";
        }
        return "unknown";
    }(), false);
    WriteNumber(os, "gl_buffer_id", event.gl_buffer_id, false);
    WriteOptionalString(os, "engine_identity", event.engine_identity, false);
    WriteOptionalNumber(os, "target", event.target, false, false);
    WriteNumber(os, "size_bytes", event.size_bytes, false);
    WriteOptionalNumber(os, "usage", event.usage, false, false);
    WriteNumber(os, "update_count", event.update_count, false);
    WriteNumber(os, "fvf", event.fvf, false);
    WriteOptionalString(os, "vertex_layout_key", event.vertex_layout_key, false);
    WriteNumber(os, "stride", event.stride, false);
    WriteOptionalNumber(os, "index_type", event.index_type, false, false);
    WriteNumber(os, "index_count", event.index_count, false);
    WriteNumber(os, "attribute_bindings", event.attribute_bindings, false);
    WriteBool(os, "range_valid", event.range_valid, false);
    WriteOptionalString(os, "validation_failure", event.validation_failure, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTraceShaderEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "type", [&](){
        switch (event.type) {
            case GlesTraceShaderEvent::Type::SOURCE_FINGERPRINT: return "source_fingerprint";
            case GlesTraceShaderEvent::Type::COMPILE_START: return "compile_start";
            case GlesTraceShaderEvent::Type::COMPILE_RESULT: return "compile_result";
            case GlesTraceShaderEvent::Type::LINK_START: return "link_start";
            case GlesTraceShaderEvent::Type::LINK_RESULT: return "link_result";
            case GlesTraceShaderEvent::Type::PROGRAM_BIND: return "program_bind";
            case GlesTraceShaderEvent::Type::PROGRAM_UNBIND: return "program_unbind";
            case GlesTraceShaderEvent::Type::UNIFORM_UPDATE: return "uniform_update";
            case GlesTraceShaderEvent::Type::UNIFORM_SKIPPED: return "uniform_skipped";
            case GlesTraceShaderEvent::Type::INVALID_LOCATION: return "invalid_location";
            case GlesTraceShaderEvent::Type::SAMPLER_ASSIGN: return "sampler_assign";
            case GlesTraceShaderEvent::Type::FALLBACK_SELECTED: return "fallback_selected";
            case GlesTraceShaderEvent::Type::UNSUPPORTED_FEATURE: return "unsupported_feature";
            case GlesTraceShaderEvent::Type::CACHE_HIT: return "cache_hit";
            case GlesTraceShaderEvent::Type::CACHE_MISS: return "cache_miss";
        }
        return "unknown";
    }(), false);
    WriteOptionalNumber(os, "shader_id", event.shader_id, false, true);
    WriteOptionalNumber(os, "shader_type", event.shader_type, false, true);
    WriteOptionalString(os, "source_fingerprint", event.source_fingerprint, false);
    WriteOptionalString(os, "variant_key", event.variant_key, false);
    WriteOptionalString(os, "compiler_log", event.compiler_log, false);
    WriteBool(os, "compile_success", event.compile_success, false);
    WriteOptionalNumber(os, "program_id", event.program_id, false, true);
    WriteOptionalString(os, "program_key", event.program_key, false);
    WriteOptionalString(os, "engine_vertex_name", event.engine_vertex_name, false);
    WriteOptionalString(os, "engine_pixel_name", event.engine_pixel_name, false);
    WriteOptionalString(os, "linker_log", event.linker_log, false);
    WriteBool(os, "link_success", event.link_success, false);
    // Attributes
    if (!event.attributes.empty()) {
        os << ",\"attributes\":[";
        for (size_t i = 0; i < event.attributes.size(); ++i) {
            if (i > 0) os << ',';
            os << "{\"location\":" << event.attributes[i].location
               << ",\"components\":" << event.attributes[i].components
               << ",\"type\":" << event.attributes[i].type
               << ",\"normalized\":" << (event.attributes[i].normalized ? "true" : "false")
               << ",\"offset\":" << event.attributes[i].offset << '}';
        }
        os << ']';
    }
    // Uniforms
    if (!event.uniforms.empty()) {
        os << ",\"uniforms\":[";
        for (size_t i = 0; i < event.uniforms.size(); ++i) {
            if (i > 0) os << ',';
            os << "{\"name\":\"" << EscapeJson(event.uniforms[i].name)
               << "\",\"location\":" << event.uniforms[i].location
               << ",\"type\":" << event.uniforms[i].type
               << ",\"count\":" << event.uniforms[i].count << '}';
        }
        os << ']';
    }
    // Samplers
    if (!event.samplers.empty()) {
        os << ",\"samplers\":[";
        for (size_t i = 0; i < event.samplers.size(); ++i) {
            if (i > 0) os << ',';
            os << "{\"name\":\"" << EscapeJson(event.samplers[i].name)
               << "\",\"location\":" << event.samplers[i].location
               << ",\"unit\":" << event.samplers[i].unit << '}';
        }
        os << ']';
    }
    WriteOptionalString(os, "uniform_name", event.uniform_name, false);
    WriteOptionalNumber(os, "uniform_location", event.uniform_location, false, true);
    WriteBool(os, "update_skipped", event.update_skipped, false);
    WriteOptionalString(os, "skip_reason", event.skip_reason, false);
    WriteOptionalString(os, "fallback_reason", event.fallback_reason, false);
    WriteOptionalString(os, "fallback_program_key", event.fallback_program_key, false);
    WriteOptionalString(os, "details", event.details, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTraceFramebufferEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "type", [&](){
        switch (event.type) {
            case GlesTraceFramebufferEvent::Type::CREATE: return "create";
            case GlesTraceFramebufferEvent::Type::BIND: return "bind";
            case GlesTraceFramebufferEvent::Type::UNBIND: return "unbind";
            case GlesTraceFramebufferEvent::Type::DELETE: return "delete";
            case GlesTraceFramebufferEvent::Type::COMPLETENESS_CHECK: return "completeness_check";
            case GlesTraceFramebufferEvent::Type::RESIZE: return "resize";
            case GlesTraceFramebufferEvent::Type::ATTACHMENT_CHANGE: return "attachment_change";
            case GlesTraceFramebufferEvent::Type::CLEAR: return "clear";
            case GlesTraceFramebufferEvent::Type::BLIT: return "blit";
            case GlesTraceFramebufferEvent::Type::RESOLVE: return "resolve";
        }
        return "unknown";
    }(), false);
    WriteNumber(os, "fbo_id", event.fbo_id, false);
    // Attachments
    if (!event.color_attachments.empty()) {
        os << ",\"color_attachments\":[";
        for (size_t i = 0; i < event.color_attachments.size(); ++i) {
            if (i > 0) os << ',';
            const auto &a = event.color_attachments[i];
            os << "{\"point\":" << a.point
               << ",\"texture\":" << a.texture
               << ",\"renderbuffer\":" << a.renderbuffer
               << ",\"format\":" << a.format
               << ",\"width\":" << a.width
               << ",\"height\":" << a.height << '}';
        }
        os << ']';
    }
    if (event.depth_attachment.texture != 0 || event.depth_attachment.renderbuffer != 0) {
        const auto &a = event.depth_attachment;
        os << ",\"depth_attachment\":{\"point\":" << a.point
           << ",\"texture\":" << a.texture
           << ",\"renderbuffer\":" << a.renderbuffer
           << ",\"format\":" << a.format
           << ",\"width\":" << a.width
           << ",\"height\":" << a.height << '}';
    }
    if (event.stencil_attachment.texture != 0 || event.stencil_attachment.renderbuffer != 0) {
        const auto &a = event.stencil_attachment;
        os << ",\"stencil_attachment\":{\"point\":" << a.point
           << ",\"texture\":" << a.texture
           << ",\"renderbuffer\":" << a.renderbuffer
           << ",\"format\":" << a.format
           << ",\"width\":" << a.width
           << ",\"height\":" << a.height << '}';
    }
    WriteOptionalNumber(os, "completeness_status", event.completeness_status, false, false);
    WriteBool(os, "is_complete", event.is_complete, false);
    WriteNumber(os, "width", event.width, false);
    WriteNumber(os, "height", event.height, false);
    WriteArray(os, "clear_color", event.clear_color, 4, false);
    WriteNumber(os, "clear_depth", event.clear_depth, false);
    WriteNumber(os, "clear_stencil", event.clear_stencil, false);
    WriteArray(os, "viewport", event.viewport, 4, false);
    WriteBool(os, "is_default_framebuffer", event.is_default_framebuffer, false);
    WriteBool(os, "is_backbuffer_fbo", event.is_backbuffer_fbo, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTraceStateEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "type", [&](){
        switch (event.type) {
            case GlesTraceStateEvent::Type::SNAPSHOT: return "snapshot";
            case GlesTraceStateEvent::Type::DEPTH_TEST: return "depth_test";
            case GlesTraceStateEvent::Type::STENCIL_TEST: return "stencil_test";
            case GlesTraceStateEvent::Type::BLEND: return "blend";
            case GlesTraceStateEvent::Type::CULL: return "cull";
            case GlesTraceStateEvent::Type::SCISSOR: return "scissor";
            case GlesTraceStateEvent::Type::VIEWPORT: return "viewport";
            case GlesTraceStateEvent::Type::COLOR_MASK: return "color_mask";
            case GlesTraceStateEvent::Type::POLYGON_OFFSET: return "polygon_offset";
            case GlesTraceStateEvent::Type::TEXTURE_BINDING: return "texture_binding";
            case GlesTraceStateEvent::Type::FRAMEBUFFER_BINDING: return "framebuffer_binding";
            case GlesTraceStateEvent::Type::PROGRAM_BINDING: return "program_binding";
            case GlesTraceStateEvent::Type::VERTEX_ATTRIB: return "vertex_attrib";
        }
        return "unknown";
    }(), false);
    WriteBool(os, "depth_test", event.depth_test, false);
    WriteOptionalNumber(os, "depth_func", event.depth_func, false, false);
    WriteBool(os, "depth_write", event.depth_write, false);
    WriteBool(os, "stencil_test", event.stencil_test, false);
    WriteOptionalNumber(os, "stencil_func", event.stencil_func, false, false);
    WriteNumber(os, "stencil_ref", event.stencil_ref, false);
    WriteNumber(os, "stencil_val_mask", event.stencil_val_mask, false);
    WriteNumber(os, "stencil_wr_mask", event.stencil_wr_mask, false);
    WriteOptionalNumber(os, "stencil_fail", event.stencil_fail, false, false);
    WriteOptionalNumber(os, "stencil_zfail", event.stencil_zfail, false, false);
    WriteOptionalNumber(os, "stencil_pass", event.stencil_pass, false, false);
    WriteBool(os, "stencil_two_sided", event.stencil_two_sided, false);
    WriteOptionalNumber(os, "back_stencil_func", event.back_stencil_func, false, false);
    WriteNumber(os, "back_stencil_ref", event.back_stencil_ref, false);
    WriteNumber(os, "back_stencil_val_mask", event.back_stencil_val_mask, false);
    WriteNumber(os, "back_stencil_wr_mask", event.back_stencil_wr_mask, false);
    WriteOptionalNumber(os, "back_stencil_fail", event.back_stencil_fail, false, false);
    WriteOptionalNumber(os, "back_stencil_zfail", event.back_stencil_zfail, false, false);
    WriteOptionalNumber(os, "back_stencil_pass", event.back_stencil_pass, false, false);
    WriteBool(os, "blend_enabled", event.blend_enabled, false);
    WriteOptionalNumber(os, "blend_src", event.blend_src, false, false);
    WriteOptionalNumber(os, "blend_dst", event.blend_dst, false, false);
    WriteOptionalNumber(os, "blend_src_alpha", event.blend_src_alpha, false, false);
    WriteOptionalNumber(os, "blend_dst_alpha", event.blend_dst_alpha, false, false);
    WriteOptionalNumber(os, "blend_eq", event.blend_eq, false, false);
    WriteOptionalNumber(os, "blend_alpha_eq", event.blend_alpha_eq, false, false);
    WriteArray(os, "blend_color", event.blend_color, 4, false);
    WriteBool(os, "cull_enabled", event.cull_enabled, false);
    WriteOptionalNumber(os, "cull_face", event.cull_face, false, false);
    WriteOptionalNumber(os, "front_face_winding", event.front_face_winding, false, false);
    WriteBool(os, "scissor_enabled", event.scissor_enabled, false);
    WriteArray(os, "scissor", event.scissor, 4, false);
    WriteArray(os, "viewport", event.viewport, 4, false);
    WriteArray(os, "color_mask", event.color_mask, 4, false);
    WriteBool(os, "polygon_offset", event.polygon_offset, false);
    WriteNumber(os, "offset_factor", event.offset_factor, false);
    WriteNumber(os, "offset_units", event.offset_units, false);
    WriteNumber(os, "active_texture_count", event.active_texture_count, false);
    WriteNumber(os, "program", event.program, false);
    WriteNumber(os, "enabled_attributes", event.enabled_attributes, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTraceErrorEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "severity", [&](){
        switch (event.severity) {
            case GlesTraceErrorEvent::Severity::INFO: return "info";
            case GlesTraceErrorEvent::Severity::WARNING: return "warning";
            case GlesTraceErrorEvent::Severity::ERROR: return "error";
            case GlesTraceErrorEvent::Severity::CRITICAL: return "critical";
        }
        return "unknown";
    }(), false);
    WriteString(os, "rule_id", event.rule_id, false);
    WriteOptionalString(os, "anomaly_category", event.anomaly_category, false);
    WriteNumber(os, "pass_index", event.pass_index, false);
    WriteUint64Array(os, "event_ids", event.event_ids, false);
    WriteString(os, "observed_values", event.observed_values, false);
    WriteString(os, "expected_condition", event.expected_condition, false);
    WriteString(os, "confidence", event.confidence, false);
    WriteOptionalString(os, "details", event.details, false);
    WriteObjectEnd(os);
    return os.str();
}

// Forward declaration for WriteUint64Array
void WriteUint64Array(std::ostream &os, const char *key, const std::vector<uint64_t> &values, bool first);

std::string ToJson(const GlesTraceTerrainEvent &event)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, event.header);
    WriteString(os, "type", [&](){
        switch (event.type) {
            case GlesTraceTerrainEvent::Type::MAP_INFO: return "map_info";
            case GlesTraceTerrainEvent::Type::TILE_WINDOW: return "tile_window";
            case GlesTraceTerrainEvent::Type::TILE_VISIBILITY: return "tile_visibility";
            case GlesTraceTerrainEvent::Type::TILE_GEOMETRY: return "tile_geometry";
            case GlesTraceTerrainEvent::Type::ATLAS_INFO: return "atlas_info";
            case GlesTraceTerrainEvent::Type::ATLAS_UPLOAD: return "atlas_upload";
            case GlesTraceTerrainEvent::Type::SHADER_SELECT: return "shader_select";
            case GlesTraceTerrainEvent::Type::TEXTURE_BINDINGS: return "texture_bindings";
            case GlesTraceTerrainEvent::Type::DRAW_SUBMITTED: return "draw_submitted";
            case GlesTraceTerrainEvent::Type::DRAW_REJECTED: return "draw_rejected";
            case GlesTraceTerrainEvent::Type::DRAW_CULLED: return "draw_culled";
            case GlesTraceTerrainEvent::Type::READBACK_SAMPLE: return "readback_sample";
        }
        return "unknown";
    }(), false);
    WriteNumber(os, "map_width", event.map_width, false);
    WriteNumber(os, "map_height", event.map_height, false);
    WriteNumber(os, "tile_size", event.tile_size, false);
    WriteNumber(os, "min_tile_x", event.min_tile_x, false);
    WriteNumber(os, "min_tile_y", event.min_tile_y, false);
    WriteNumber(os, "max_tile_x", event.max_tile_x, false);
    WriteNumber(os, "max_tile_y", event.max_tile_y, false);
    WriteNumber(os, "visible_tiles", event.visible_tiles, false);
    WriteNumber(os, "culled_tiles", event.culled_tiles, false);
    WriteNumber(os, "tile_x", event.tile_x, false);
    WriteNumber(os, "tile_y", event.tile_y, false);
    WriteNumber(os, "tile_vertex_count", event.tile_vertex_count, false);
    WriteNumber(os, "tile_index_count", event.tile_index_count, false);
    WriteArray(os, "tile_uv_min", event.tile_uv_min, 2, false);
    WriteArray(os, "tile_uv_max", event.tile_uv_max, 2, false);
    WriteNumber(os, "atlas_width", event.atlas_width, false);
    WriteNumber(os, "atlas_height", event.atlas_height, false);
    WriteOptionalNumber(os, "atlas_format", event.atlas_format, false, false);
    WriteNumber(os, "atlas_tiles", event.atlas_tiles, false);
    WriteOptionalString(os, "atlas_fingerprint", event.atlas_fingerprint, false);
    WriteNumber(os, "base_texture", event.base_texture, false);
    WriteNumber(os, "detail_texture", event.detail_texture, false);
    WriteNumber(os, "lightmap_texture", event.lightmap_texture, false);
    WriteNumber(os, "shroud_texture", event.shroud_texture, false);
    WriteNumber(os, "terrain_program", event.terrain_program, false);
    WriteOptionalString(os, "terrain_program_key", event.terrain_program_key, false);
    WriteString(os, "draw_result", [&](){
        switch (event.draw_result) {
            case GlesTraceTerrainEvent::DrawResult::SUBMITTED: return "submitted";
            case GlesTraceTerrainEvent::DrawResult::REJECTED: return "rejected";
            case GlesTraceTerrainEvent::DrawResult::CULLED: return "culled";
            case GlesTraceTerrainEvent::DrawResult::NO_SHADER: return "no_shader";
            case GlesTraceTerrainEvent::DrawResult::NO_TEXTURE: return "no_texture";
            case GlesTraceTerrainEvent::DrawResult::INVALID_FBO: return "invalid_fbo";
        }
        return "unknown";
    }(), false);
    WriteOptionalString(os, "rejection_reason", event.rejection_reason, false);
    WriteNumber(os, "fbo_id", event.fbo_id, false);
    WriteBool(os, "fbo_has_depth", event.fbo_has_depth, false);
    WriteBool(os, "fbo_has_stencil", event.fbo_has_stencil, false);
    WriteNumber(os, "readback_width", event.readback_width, false);
    WriteNumber(os, "readback_height", event.readback_height, false);
    WriteOptionalNumber(os, "readback_format", event.readback_format, false, false);
    WriteOptionalString(os, "readback_stage", event.readback_stage, false);
    WriteObjectEnd(os);
    return os.str();
}

std::string ToJson(const GlesTraceSessionSummary &summary)
{
    std::ostringstream os;
    WriteObjectStart(os);
    WriteHeader(os, summary.header);
    WriteNumber(os, "total_frames", summary.total_frames, false);
    WriteNumber(os, "total_draws", summary.total_draws, false);
    WriteNumber(os, "total_scenes", summary.total_scenes, false);
    WriteNumber(os, "total_passes", summary.total_passes, false);
    WriteNumber(os, "total_textures", summary.total_textures, false);
    WriteNumber(os, "total_buffers", summary.total_buffers, false);
    WriteNumber(os, "total_programs", summary.total_programs, false);
    WriteNumber(os, "total_fbos", summary.total_fbos, false);
    WriteNumber(os, "total_errors", summary.total_errors, false);
    WriteNumber(os, "total_anomalies", summary.total_anomalies, false);
    WriteNumber(os, "total_cpu_ms", summary.total_cpu_ms, false);
    WriteNumber(os, "total_swap_ms", summary.total_swap_ms, false);
    WriteNumber(os, "avg_frame_ms", summary.avg_frame_ms, false);
    WriteNumber(os, "terrain_draws", summary.terrain_draws, false);
    WriteNumber(os, "model_draws", summary.model_draws, false);
    WriteNumber(os, "water_draws", summary.water_draws, false);
    WriteNumber(os, "shadow_draws", summary.shadow_draws, false);
    WriteNumber(os, "ui_draws", summary.ui_draws, false);
    WriteNumber(os, "texture_creates", summary.texture_creates, false);
    WriteNumber(os, "texture_deletes", summary.texture_deletes, false);
    WriteNumber(os, "buffer_creates", summary.buffer_creates, false);
    WriteNumber(os, "buffer_deletes", summary.buffer_deletes, false);
    WriteNumber(os, "program_builds", summary.program_builds, false);
    WriteNumber(os, "program_refusals", summary.program_refusals, false);
    WriteNumber(os, "fbo_creates", summary.fbo_creates, false);
    WriteNumber(os, "fbo_failures", summary.fbo_failures, false);
    WriteArray(os, "anomalies_by_severity", summary.anomalies_by_severity, 4, false);
    WriteStringArray(os, "top_anomaly_rules", std::vector<std::string>(summary.top_anomaly_rules, summary.top_anomaly_rules + 10), false);
    WriteOptionalString(os, "gles_vendor", summary.gles_vendor, false);
    WriteOptionalString(os, "gles_renderer", summary.gles_renderer, false);
    WriteOptionalString(os, "gles_version", summary.gles_version, false);
    WriteOptionalString(os, "gles_sl_version", summary.gles_sl_version, false);
    WriteNumber(os, "gles_major", summary.gles_major, false);
    WriteNumber(os, "gles_minor", summary.gles_minor, false);
    WriteNumber(os, "depth_bits", summary.depth_bits, false);
    WriteNumber(os, "stencil_bits", summary.stencil_bits, false);
    WriteOptionalString(os, "egl_config", summary.egl_config, false);
    WriteObjectEnd(os);
    return os.str();
}

} // namespace GlesTraceJson