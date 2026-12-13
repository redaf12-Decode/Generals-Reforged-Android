// SPDX-License-Identifier: GPL-3.0-or-later
// Test program to validate GLES trace JSONL schema

#include "GlesTraceTypes.h"
#include "GlesTraceJson.h"
#include <iostream>
#include <fstream>
#include <sstream>

int main() {
    std::cout << "Testing GLES Trace JSONL Schema Validation..." << std::endl;
    
    // Test 1: GlesTraceSceneEvent
    {
        GlesTraceSceneEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.scene_id = 1;
        event.header.frame_id = 100;
        event.header.thread_id = 0x1234;
        event.header.timestamp_ns = 1234567890;
        event.header.event_type = "scene_begin";
        event.scene_event_type = GlesTraceSceneEventType::CREATED;
        event.scene_name = "main_menu";
        event.scene_source = "map_01";
        event.camera_position[0] = 0.0f; event.camera_position[1] = 10.0f; event.camera_position[2] = 20.0f;
        event.viewport_w = 1920; event.viewport_h = 1080;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 1 - Scene Event: " << (json.find("scene_begin") != std::string::npos ? "PASS" : "FAIL") << std::endl;
        std::cout << "  JSON: " << json.substr(0, 200) << "..." << std::endl;
    }
    
    // Test 2: GlesTraceFrameEvent
    {
        GlesTraceFrameEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "frame_begin";
        event.frame_type = GlesTraceFrameEvent::Type::BEGIN;
        event.cpu_ms = 16.67;
        event.draws_submitted = 500;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 2 - Frame Event: " << (json.find("frame_begin") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 3: GlesTraceDrawEvent
    {
        GlesTraceDrawEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "draw_begin";
        event.pass_index = 0;
        event.program_id = 42;
        event.program_key = "terrain_base";
        event.primitive_type = GL_TRIANGLES;
        event.vertex_count = 1000;
        event.index_count = 1500;
        event.primitive_count = 500;
        event.result = GlesTraceDrawEvent::Result::SUBMITTED;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 3 - Draw Event: " << (json.find("draw_begin") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 4: GlesTraceTextureEvent
    {
        GlesTraceTextureEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "texture_create";
        event.type = GlesTraceTextureEvent::Type::CREATE;
        event.gl_texture_id = 1001;
        event.width = 512;
        event.height = 512;
        event.internal_format = GL_RGBA8;
        event.upload_bytes = 1048576;
        event.upload_success = true;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 4 - Texture Event: " << (json.find("texture_create") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 5: GlesTraceShaderEvent
    {
        GlesTraceShaderEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "program_link_result";
        event.type = GlesTraceShaderEvent::Type::LINK_RESULT;
        event.program_id = 42;
        event.program_key = "terrain_base";
        event.link_success = true;
        event.engine_vertex_name = "terrain_vs";
        event.engine_pixel_name = "terrain_ps";
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 5 - Shader Event: " << (json.find("program_link_result") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 6: GlesTraceFramebufferEvent
    {
        GlesTraceFramebufferEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "framebuffer_create";
        event.type = GlesTraceFramebufferEvent::Type::CREATE;
        event.fbo_id = 1;
        event.width = 1920;
        event.height = 1080;
        event.is_complete = true;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 6 - Framebuffer Event: " << (json.find("framebuffer_create") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 7: GlesTraceStateEvent
    {
        GlesTraceStateEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "state_snapshot";
        event.type = GlesTraceStateEvent::Type::SNAPSHOT;
        event.depth_test = true;
        event.depth_func = GL_LESS;
        event.blend_enabled = true;
        event.blend_src = GL_SRC_ALPHA;
        event.blend_dst = GL_ONE_MINUS_SRC_ALPHA;
        event.program = 42;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 7 - State Event: " << (json.find("state_snapshot") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 8: GlesTraceErrorEvent
    {
        GlesTraceErrorEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "anomaly";
        event.severity = GlesTraceErrorEvent::Severity::ERROR;
        event.rule_id = "TERRAIN_NO_DRAW";
        event.anomaly_category = "terrain";
        event.pass_index = 0;
        event.observed_values = "{\"terrain_draws\":0}";
        event.expected_condition = "Terrain draws > 0";
        event.confidence = "high";
        event.details = "No terrain tiles submitted this frame";
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 8 - Error Event: " << (json.find("anomaly") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 9: GlesTraceTerrainEvent - MAP_INFO
    {
        GlesTraceTerrainEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "terrain_map_info";
        event.type = GlesTraceTerrainEvent::Type::MAP_INFO;
        event.map_width = 256;
        event.map_height = 256;
        event.tile_size = 32;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 9 - Terrain Map Info: " << (json.find("map_info") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 10: GlesTraceTerrainEvent - TILE_WINDOW
    {
        GlesTraceTerrainEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "terrain_tile_window";
        event.type = GlesTraceTerrainEvent::Type::TILE_WINDOW;
        event.min_tile_x = 0;
        event.min_tile_y = 0;
        event.max_tile_x = 15;
        event.max_tile_y = 15;
        event.visible_tiles = 200;
        event.culled_tiles = 56;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 10 - Terrain Tile Window: " << (json.find("tile_window") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 11: GlesTraceTerrainEvent - TILE_GEOMETRY
    {
        GlesTraceTerrainEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "terrain_tile_geometry";
        event.type = GlesTraceTerrainEvent::Type::TILE_GEOMETRY;
        event.tile_x = 5;
        event.tile_y = 7;
        event.tile_vertex_count = 6;
        event.tile_index_count = 6;
        event.tile_uv_min[0] = 0.0f; event.tile_uv_min[1] = 0.0f;
        event.tile_uv_max[0] = 1.0f; event.tile_uv_max[1] = 1.0f;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 11 - Terrain Tile Geometry: " << (json.find("tile_geometry") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 12: GlesTraceTerrainEvent - TEXTURE_BINDINGS
    {
        GlesTraceTerrainEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "terrain_texture_bindings";
        event.type = GlesTraceTerrainEvent::Type::TEXTURE_BINDINGS;
        event.base_texture = 1001;
        event.detail_texture = 1002;
        event.lightmap_texture = 1003;
        event.shroud_texture = 1004;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 12 - Terrain Texture Bindings: " << (json.find("texture_bindings") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 13: GlesTraceTerrainEvent - DRAW_SUBMITTED
    {
        GlesTraceTerrainEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "terrain_draw_result";
        event.type = GlesTraceTerrainEvent::Type::DRAW_SUBMITTED;
        event.tile_x = 5;
        event.tile_y = 7;
        event.draw_result = GlesTraceTerrainEvent::DrawResult::SUBMITTED;
        event.fbo_id = 1;
        event.fbo_has_depth = true;
        event.fbo_has_stencil = false;
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 13 - Terrain Draw Submitted: " << (json.find("draw_submitted") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 14: GlesTraceTerrainEvent - READBACK_SAMPLE
    {
        GlesTraceTerrainEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.frame_id = 100;
        event.header.event_type = "terrain_readback";
        event.type = GlesTraceTerrainEvent::Type::READBACK_SAMPLE;
        event.readback_width = 64;
        event.readback_height = 64;
        event.readback_format = GL_RGBA;
        event.readback_stage = "after_draw";
        event.readback_data.resize(64 * 64 * 4, 255);
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Test 14 - Terrain Readback: " << (json.find("readback_sample") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    // Test 15: GlesTraceSessionSummary
    {
        GlesTraceSessionSummary summary;
        summary.header = GlesTraceEventHeader();
        summary.header.session_id = "test-session-123";
        summary.header.event_type = "session_summary";
        summary.total_frames = 1000;
        summary.total_draws = 500000;
        summary.total_scenes = 10;
        summary.terrain_draws = 150000;
        summary.model_draws = 200000;
        summary.water_draws = 50000;
        summary.shadow_draws = 50000;
        summary.ui_draws = 50000;
        summary.avg_frame_ms = 16.67;
        summary.gles_vendor = "ARM";
        summary.gles_renderer = "Mali-G78";
        summary.gles_version = "OpenGL ES 3.2";
        summary.gles_major = 3;
        summary.gles_minor = 2;
        
        std::string json = GlesTraceJson::ToJson(summary);
        std::cout << "Test 15 - Session Summary: " << (json.find("session_summary") != std::string::npos ? "PASS" : "FAIL") << std::endl;
    }
    
    std::cout << "\nAll schema validation tests completed!" << std::endl;
    return 0;
}