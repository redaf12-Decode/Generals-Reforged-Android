// SPDX-License-Identifier: GPL-3.0-or-later
// Test program to validate GLES trace JSONL output

#include "GlesTraceTypes.h"
#include "GlesTraceJson.h"
#include <iostream>
#include <fstream>

int main() {
    std::cout << "Testing GLES Trace JSONL Output..." << std::endl;
    
    // Test 1: Scene event
    {
        GlesTraceSceneEvent event;
        event.header = GlesTraceEventHeader();
        event.header.session_id = "test-session-123";
        event.header.scene_id = 1;
        event.header.scene_generation = 1;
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
        std::cout << "Scene Event: " << json << std::endl;
        
        // Validate JSON structure
        if (json.find("scene_begin") == std::string::npos) {
            std::cerr << "FAIL: Missing event_type" << std::endl;
            return 1;
        }
        if (json.find("main_menu") == std::string::npos) {
            std::cerr << "FAIL: Missing scene_name" << std::endl;
            return 1;
        }
    }
    
    // Test 2: Terrain events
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
        std::cout << "Terrain Map Info: " << json << std::endl;
        
        if (json.find("map_info") == std::string::npos) {
            std::cerr << "FAIL: Missing terrain type" << std::endl;
            return 1;
        }
        if (json.find("256") == std::string::npos) {
            std::cerr << "FAIL: Missing map dimensions" << std::endl;
            return 1;
        }
    }
    
    // Test 3: Tile window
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
        std::cout << "Terrain Tile Window: " << json << std::endl;
    }
    
    // Test 4: Tile geometry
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
        std::cout << "Terrain Tile Geometry: " << json << std::endl;
    }
    
    // Test 5: Texture bindings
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
        std::cout << "Terrain Texture Bindings: " << json << std::endl;
    }
    
    // Test 6: Draw submitted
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
        std::cout << "Terrain Draw Submitted: " << json << std::endl;
    }
    
    // Test 7: Error event (anomaly)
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
        event.event_ids = {1001, 1002, 1003};
        event.observed_values = "{\"terrain_draws\":0}";
        event.expected_condition = "Terrain draws > 0";
        event.confidence = "high";
        event.details = "No terrain tiles submitted this frame";
        
        std::string json = GlesTraceJson::ToJson(event);
        std::cout << "Error Event: " << json << std::endl;
    }
    
    // Test 8: Session summary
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
        std::cout << "Session Summary: " << json << std::endl;
    }
    
    std::cout << "\nAll JSONL output tests passed!" << std::endl;
    return 0;
}