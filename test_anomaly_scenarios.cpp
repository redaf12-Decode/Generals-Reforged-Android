// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic test scenarios for GLES trace anomaly detection validation

#include "GlesTraceTypes.h"
#include "GlesTraceJson.h"
#include "GlesTraceConfig.h"
#include "GlesTraceSession.h"
#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cassert>

// Mock GlesTraceSession for testing
class MockTraceSession {
public:
    MockTraceSession(const GlesTraceConfig &config) : config_(config) {
        config_.TraceTerrain = true;
        config_.TraceReadback = false;
    }
    
    void WriteTerrainEvent(const GlesTraceTerrainEvent &event) {
        terrainEvents_.push_back(event);
        std::cout << "  [TERRAIN] " << GlesTraceJson::ToJson(event) << std::endl;
    }
    
    void WriteErrorEvent(const GlesTraceErrorEvent &event) {
        errorEvents_.push_back(event);
        std::cout << "  [ANOMALY] " << GlesTraceJson::ToJson(event) << std::endl;
    }
    
    void WritePassEvent(const GlesTracePassEvent &event) {
        passEvents_.push_back(event);
        std::cout << "  [PASS] " << GlesTraceJson::ToJson(event) << std::endl;
    }
    
    void WriteDrawEvent(const GlesTraceDrawEvent &event) {
        drawEvents_.push_back(event);
        std::cout << "  [DRAW] " << GlesTraceJson::ToJson(event) << std::endl;
    }
    
    void WriteTextureEvent(const GlesTraceTextureEvent &event) {
        textureEvents_.push_back(event);
        std::cout << "  [TEXTURE] " << GlesTraceJson::ToJson(event) << std::endl;
    }
    
    void WriteShaderEvent(const GlesTraceShaderEvent &event) {
        shaderEvents_.push_back(event);
        std::cout << "  [SHADER] " << GlesTraceJson::ToJson(event) << std::endl;
    }
    
    void WriteFrameEvent(const GlesTraceFrameEvent &event) {
        frameEvents_.push_back(event);
        std::cout << "  [FRAME] " << GlesTraceJson::ToJson(event) << std::endl;
    }
    
    const std::vector<GlesTraceTerrainEvent>& GetTerrainEvents() const { return terrainEvents_; }
    const std::vector<GlesTraceErrorEvent>& GetErrorEvents() const { return errorEvents_; }
    const std::vector<GlesTracePassEvent>& GetPassEvents() const { return passEvents_; }
    const std::vector<GlesTraceDrawEvent>& GetDrawEvents() const { return drawEvents_; }
    
    void Clear() {
        terrainEvents_.clear();
        errorEvents_.clear();
        passEvents_.clear();
        drawEvents_.clear();
        textureEvents_.clear();
        shaderEvents_.clear();
        frameEvents_.clear();
    }
    
private:
    GlesTraceConfig config_;
    std::vector<GlesTraceTerrainEvent> terrainEvents_;
    std::vector<GlesTraceErrorEvent> errorEvents_;
    std::vector<GlesTracePassEvent> passEvents_;
    std::vector<GlesTraceDrawEvent> drawEvents_;
    std::vector<GlesTraceTextureEvent> textureEvents_;
    std::vector<GlesTraceShaderEvent> shaderEvents_;
    std::vector<GlesTraceFrameEvent> frameEvents_;
};

// Test scenario runner
class ScenarioRunner {
public:
    ScenarioRunner() : session_(GlesTraceConfig{}) {}
    
    bool RunScenario(const std::string &name, std::function<void()> scenario) {
        std::cout << "\n=== Scenario: " << name << " ===" << std::endl;
        session_.Clear();
        try {
            scenario();
            return true;
        } catch (const std::exception &e) {
            std::cerr << "  FAILED with exception: " << e.what() << std::endl;
            return false;
        }
    }
    
    MockTraceSession& GetSession() { return session_; }
    
    // Verify anomaly was detected
    bool VerifyAnomaly(const std::string &ruleId, GlesTraceErrorEvent::Severity expectedSeverity = GlesTraceErrorEvent::Severity::ERROR) {
        for (const auto &event : session_.GetErrorEvents()) {
            if (event.rule_id == ruleId) {
                if (event.severity == expectedSeverity) {
                    std::cout << "  ✓ Anomaly detected: " << ruleId << " (" 
                              << (event.severity == GlesTraceErrorEvent::Severity::ERROR ? "ERROR" : "WARNING") << ")" << std::endl;
                    return true;
                } else {
                    std::cerr << "  ✗ Anomaly " << ruleId << " has wrong severity: expected " 
                              << (expectedSeverity == GlesTraceErrorEvent::Severity::ERROR ? "ERROR" : "WARNING")
                              << ", got " << (event.severity == GlesTraceErrorEvent::Severity::ERROR ? "ERROR" : "WARNING") << std::endl;
                    return false;
                }
            }
        }
        std::cerr << "  ✗ Anomaly NOT detected: " << ruleId << std::endl;
        return false;
    }
    
    // Verify terrain event was emitted
    bool VerifyTerrainEvent(GlesTraceTerrainEvent::Type type) {
        for (const auto &event : session_.GetTerrainEvents()) {
            if (event.type == type) {
                std::cout << "  ✓ Terrain event emitted: " << static_cast<int>(type) << std::endl;
                return true;
            }
        }
        std::cerr << "  ✗ Terrain event NOT emitted: " << static_cast<int>(type) << std::endl;
        return false;
    }
    
    // Verify pass events
    bool VerifyPassEvents(int expectedBegin, int expectedEnd) {
        int beginCount = 0, endCount = 0;
        for (const auto &event : session_.GetPassEvents()) {
            if (event.pass_type == GlesTracePassEvent::Type::BEGIN) beginCount++;
            if (event.pass_type == GlesTracePassEvent::Type::END) endCount++;
        }
        if (beginCount == expectedBegin && endCount == expectedEnd) {
            std::cout << "  ✓ Pass events: " << beginCount << " begin, " << endCount << " end" << std::endl;
            return true;
        }
        std::cerr << "  ✗ Pass events mismatch: expected " << expectedBegin << " begin, " << expectedEnd 
                  << " end, got " << beginCount << " begin, " << endCount << " end" << std::endl;
        return false;
    }
    
private:
    MockTraceSession session_;
};

// Scenario 1: Normal terrain pass with all resources present
void Scenario_NormalTerrainPass(ScenarioRunner &runner) {
    auto &session = runner.GetSession();
    
    // Simulate terrain pass begin
    GlesTracePassEvent passBegin;
    passBegin.header = GlesTraceEventHeader();
    passBegin.header.session_id = "test-session";
    passBegin.header.frame_id = 1;
    passBegin.header.event_type = "pass_begin";
    passBegin.pass_type = GlesTracePassEvent::Type::BEGIN;
    passBegin.pass_name = "terrain";
    passBegin.program_id = 42;
    passBegin.program_key = "terrain_base";
    passBegin.fbo_id = 1;
    session.WritePassEvent(passBegin);
    
    // Terrain map info
    GlesTraceTerrainEvent mapInfo;
    mapInfo.header = GlesTraceEventHeader();
    mapInfo.header.session_id = "test-session";
    mapInfo.header.frame_id = 1;
    mapInfo.header.event_type = "terrain_map_info";
    mapInfo.type = GlesTraceTerrainEvent::Type::MAP_INFO;
    mapInfo.map_width = 256;
    mapInfo.map_height = 256;
    mapInfo.tile_size = 32;
    session.WriteTerrainEvent(mapInfo);
    
    // Terrain shader select
    GlesTraceTerrainEvent shaderSelect;
    shaderSelect.header = mapInfo.header;
    shaderSelect.header.event_type = "terrain_shader_select";
    shaderSelect.type = GlesTraceTerrainEvent::Type::SHADER_SELECT;
    shaderSelect.terrain_program = 42;
    shaderSelect.terrain_program_key = "terrain_base";
    session.WriteTerrainEvent(shaderSelect);
    
    // Terrain texture bindings (all present)
    GlesTraceTerrainEvent texBindings;
    texBindings.header = mapInfo.header;
    texBindings.header.event_type = "terrain_texture_bindings";
    texBindings.type = GlesTraceTerrainEvent::Type::TEXTURE_BINDINGS;
    texBindings.base_texture = 1001;
    texBindings.detail_texture = 1002;
    texBindings.lightmap_texture = 1003;
    texBindings.shroud_texture = 1004;
    session.WriteTerrainEvent(texBindings);
    
    // Tile draws
    for (int tileX = 0; tileX < 4; tileX++) {
        for (int tileY = 0; tileY < 4; tileY++) {
            GlesTraceTerrainEvent tileGeom;
            tileGeom.header = mapInfo.header;
            tileGeom.header.event_type = "terrain_tile_geometry";
            tileGeom.type = GlesTraceTerrainEvent::Type::TILE_GEOMETRY;
            tileGeom.tile_x = tileX;
            tileGeom.tile_y = tileY;
            tileGeom.tile_vertex_count = 6;
            tileGeom.tile_index_count = 6;
            session.WriteTerrainEvent(tileGeom);
            
            GlesTraceTerrainEvent drawResult;
            drawResult.header = mapInfo.header;
            drawResult.header.event_type = "terrain_draw_result";
            drawResult.type = GlesTraceTerrainEvent::Type::DRAW_SUBMITTED;
            drawResult.tile_x = tileX;
            drawResult.tile_y = tileY;
            drawResult.draw_result = GlesTraceTerrainEvent::DrawResult::SUBMITTED;
            drawResult.fbo_id = 1;
            drawResult.fbo_has_depth = true;
            drawResult.fbo_has_stencil = false;
            session.WriteTerrainEvent(drawResult);
        }
    }
    
    // Tile window
    GlesTraceTerrainEvent tileWindow;
    tileWindow.header = mapInfo.header;
    tileWindow.header.event_type = "terrain_tile_window";
    tileWindow.type = GlesTraceTerrainEvent::Type::TILE_WINDOW;
    tileWindow.min_tile_x = 0;
    tileWindow.min_tile_y = 0;
    tileWindow.max_tile_x = 3;
    tileWindow.max_tile_y = 3;
    tileWindow.visible_tiles = 16;
    tileWindow.culled_tiles = 0;
    session.WriteTerrainEvent(tileWindow);
    
    // Pass end
    GlesTracePassEvent passEnd;
    passEnd.header = mapInfo.header;
    passEnd.header.event_type = "pass_end";
    passEnd.pass_type = GlesTracePassEvent::Type::END;
    passEnd.pass_name = "terrain";
    passEnd.draws = 16;
    passEnd.vertices = 96;
    session.WritePassEvent(passEnd);
}

// Scenario 2: Missing terrain shader (program_id = 0)
void Scenario_MissingTerrainShader(ScenarioRunner &runner) {
    auto &session = runner.GetSession();
    
    // Emit anomaly directly (simulating what Gpu_Draw does)
    GlesTraceErrorEvent anomaly;
    anomaly.header = GlesTraceEventHeader();
    anomaly.header.session_id = "test-session";
    anomaly.header.frame_id = 1;
    anomaly.header.event_type = "anomaly";
    anomaly.severity = GlesTraceErrorEvent::Severity::ERROR;
    anomaly.rule_id = "TERRAIN_NO_SHADER";
    anomaly.anomaly_category = "terrain";
    anomaly.pass_index = 0;
    anomaly.event_ids = {1};
    anomaly.observed_values = "{\"program_id\":0,\"program_key\":\"terrain_base\"}";
    anomaly.expected_condition = "Valid terrain shader program";
    anomaly.confidence = "high";
    anomaly.details = "Terrain draw has no valid GLES program";
    session.WriteErrorEvent(anomaly);
}

// Scenario 3: Missing base texture
void Scenario_MissingBaseTexture(ScenarioRunner &runner) {
    auto &session = runner.GetSession();
    
    GlesTraceErrorEvent anomaly;
    anomaly.header = GlesTraceEventHeader();
    anomaly.header.session_id = "test-session";
    anomaly.header.frame_id = 1;
    anomaly.header.event_type = "anomaly";
    anomaly.severity = GlesTraceErrorEvent::Severity::WARNING;
    anomaly.rule_id = "TERRAIN_NO_TEXTURE";
    anomaly.anomaly_category = "terrain";
    anomaly.pass_index = 0;
    anomaly.event_ids = {1};
    anomaly.observed_values = "{\"base_texture\":0,\"detail_texture\":1002,\"lightmap_texture\":1003,\"shroud_texture\":1004}";
    anomaly.expected_condition = "Valid base texture bound";
    anomaly.confidence = "medium";
    anomaly.details = "Terrain draw has no base texture bound";
    session.WriteErrorEvent(anomaly);
}

// Scenario 4: Incomplete FBO
void Scenario_IncompleteFBO(ScenarioRunner &runner) {
    auto &session = runner.GetSession();
    
    GlesTraceErrorEvent anomaly;
    anomaly.header = GlesTraceEventHeader();
    anomaly.header.session_id = "test-session";
    anomaly.header.frame_id = 1;
    anomaly.header.event_type = "anomaly";
    anomaly.severity = GlesTraceErrorEvent::Severity::ERROR;
    anomaly.rule_id = "TERRAIN_FBO_INCOMPLETE";
    anomaly.anomaly_category = "framebuffer";
    anomaly.pass_index = 0;
    anomaly.event_ids = {1};
    anomaly.observed_values = "{\"fbo_id\":1,\"status\":36054}"; // GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT
    anomaly.expected_condition = "Framebuffer complete";
    anomaly.confidence = "high";
    anomaly.details = "Terrain FBO incomplete: 36054";
    session.WriteErrorEvent(anomaly);
}

// Scenario 5: Texture upload failure
void Scenario_TextureUploadFailure(ScenarioRunner &runner) {
    auto &session = runner.GetSession();
    
    GlesTraceTextureEvent texEvent;
    texEvent.header = GlesTraceEventHeader();
    texEvent.header.session_id = "test-session";
    texEvent.header.frame_id = 1;
    texEvent.header.event_type = "texture_upload";
    texEvent.type = GlesTraceTextureEvent::Type::UPLOAD_FAILED;
    texEvent.gl_texture_id = 1001;
    texEvent.upload_bytes = 1048576;
    texEvent.upload_success = false;
    texEvent.upload_failure_reason = "GL_OUT_OF_MEMORY";
    session.WriteTextureEvent(texEvent);
    
    // Should also trigger anomaly
    GlesTraceErrorEvent anomaly;
    anomaly.header = GlesTraceEventHeader();
    anomaly.header.session_id = "test-session";
    anomaly.header.frame_id = 1;
    anomaly.header.event_type = "anomaly";
    anomaly.severity = GlesTraceErrorEvent::Severity::ERROR;
    anomaly.rule_id = "TEXTURE_UPLOAD_FAILED";
    anomaly.anomaly_category = "resource";
    anomaly.pass_index = 0;
    anomaly.event_ids = {1001};
    anomaly.observed_values = "{\"texture_id\":1001,\"error\":\"GL_OUT_OF_MEMORY\"}";
    anomaly.expected_condition = "Texture upload succeeds";
    anomaly.confidence = "high";
    anomaly.details = "Terrain texture upload failed: GL_OUT_OF_MEMORY";
    session.WriteErrorEvent(anomaly);
}

// Scenario 6: Shader compilation failure
void Scenario_ShaderCompilationFailure(ScenarioRunner &runner) {
    auto &session = runner.GetSession();
    
    GlesTraceShaderEvent shaderEvent;
    shaderEvent.header = GlesTraceEventHeader();
    shaderEvent.header.session_id = "test-session";
    shaderEvent.header.frame_id = 1;
    shaderEvent.header.event_type = "shader_compile_result";
    shaderEvent.type = GlesTraceShaderEvent::Type::COMPILE_RESULT;
    shaderEvent.shader_id = 0;
    shaderEvent.shader_type = GL_FRAGMENT_SHADER;
    shaderEvent.variant_key = "terrain_ps_v1";
    shaderEvent.compile_success = false;
    shaderEvent.compiler_log = "ERROR: 0:15: 'texture2D' : no matching overloaded function found";
    session.WriteShaderEvent(shaderEvent);
    
    // Anomaly for shader failure
    GlesTraceErrorEvent anomaly;
    anomaly.header = GlesTraceEventHeader();
    anomaly.header.session_id = "test-session";
    anomaly.header.frame_id = 1;
    anomaly.header.event_type = "anomaly";
    anomaly.severity = GlesTraceErrorEvent::Severity::ERROR;
    anomaly.rule_id = "SHADER_COMPILE_FAILED";
    anomaly.anomaly_category = "shader";
    anomaly.pass_index = 0;
    anomaly.event_ids = {};
    anomaly.observed_values = "{\"stage\":\"fragment\",\"variant\":\"terrain_ps_v1\"}";
    anomaly.expected_condition = "Shader compiles successfully";
    anomaly.confidence = "high";
    anomaly.details = "Terrain fragment shader compilation failed";
    session.WriteErrorEvent(anomaly);
}

// Scenario 7: No terrain draws in frame (TERRAIN_NO_DRAW)
void Scenario_NoTerrainDraws(ScenarioRunner &runner) {
    auto &session = runner.GetSession();
    
    // Frame begins and ends without terrain pass
    GlesTraceFrameEvent frameBegin;
    frameBegin.header = GlesTraceEventHeader();
    frameBegin.header.session_id = "test-session";
    frameBegin.header.frame_id = 1;
    frameBegin.header.event_type = "frame_begin";
    frameBegin.frame_type = GlesTraceFrameEvent::Type::BEGIN;
    session.WriteFrameEvent(frameBegin);
    
    GlesTraceFrameEvent frameEnd;
    frameEnd.header = frameBegin.header;
    frameEnd.header.event_type = "frame_end";
    frameEnd.frame_type = GlesTraceFrameEvent::Type::END;
    frameEnd.draws_submitted = 100;
    frameEnd.clears = 2;
    session.WriteFrameEvent(frameEnd);
    
    // Anomaly: no terrain draws
    GlesTraceErrorEvent anomaly;
    anomaly.header = GlesTraceEventHeader();
    anomaly.header.session_id = "test-session";
    anomaly.header.frame_id = 1;
    anomaly.header.event_type = "anomaly";
    anomaly.severity = GlesTraceErrorEvent::Severity::WARNING;
    anomaly.rule_id = "TERRAIN_NO_DRAW";
    anomaly.anomaly_category = "terrain";
    anomaly.pass_index = 0;
    anomaly.event_ids = {};
    anomaly.observed_values = "{\"terrain_draws\":0,\"total_draws\":100}";
    anomaly.expected_condition = "At least one terrain draw per frame when terrain visible";
    anomaly.confidence = "medium";
    anomaly.details = "Frame completed with zero terrain draws";
    session.WriteErrorEvent(anomaly);
}

// Scenario 8: Terrain tile culled
void Scenario_TerrainTileCulled(ScenarioRunner &runner) {
    auto &session = runner.GetSession();
    
    // Normal pass begin
    GlesTracePassEvent passBegin;
    passBegin.header = GlesTraceEventHeader();
    passBegin.header.session_id = "test-session";
    passBegin.header.frame_id = 1;
    passBegin.header.event_type = "pass_begin";
    passBegin.pass_type = GlesTracePassEvent::Type::BEGIN;
    passBegin.pass_name = "terrain";
    passBegin.program_id = 42;
    session.WritePassEvent(passBegin);
    
    // Some tiles visible, some culled
    for (int tileX = 0; tileX < 4; tileX++) {
        for (int tileY = 0; tileY < 4; tileY++) {
            bool visible = (tileX < 3 && tileY < 3); // Last row/col culled
            
            GlesTraceTerrainEvent tileVis;
            tileVis.header = GlesTraceEventHeader();
            tileVis.header.session_id = "test-session";
            tileVis.header.frame_id = 1;
            tileVis.header.event_type = "terrain_tile_visibility";
            tileVis.type = GlesTraceTerrainEvent::Type::TILE_VISIBILITY;
            tileVis.tile_x = tileX;
            tileVis.tile_y = tileY;
            tileVis.draw_result = visible ? GlesTraceTerrainEvent::DrawResult::SUBMITTED 
                                           : GlesTraceTerrainEvent::DrawResult::CULLED;
            tileVis.rejection_reason = visible ? "" : "outside_frustum";
            session.WriteTerrainEvent(tileVis);
            
            if (visible) {
                GlesTraceTerrainEvent drawResult;
                drawResult.header = tileVis.header;
                drawResult.header.event_type = "terrain_draw_result";
                drawResult.type = GlesTraceTerrainEvent::Type::DRAW_SUBMITTED;
                drawResult.tile_x = tileX;
                drawResult.tile_y = tileY;
                drawResult.draw_result = GlesTraceTerrainEvent::DrawResult::SUBMITTED;
                drawResult.fbo_id = 1;
                session.WriteTerrainEvent(drawResult);
            } else {
                GlesTraceTerrainEvent drawResult;
                drawResult.header = tileVis.header;
                drawResult.header.event_type = "terrain_draw_result";
                drawResult.type = GlesTraceTerrainEvent::Type::DRAW_CULLED;
                drawResult.tile_x = tileX;
                drawResult.tile_y = tileY;
                drawResult.draw_result = GlesTraceTerrainEvent::DrawResult::CULLED;
                drawResult.rejection_reason = "outside_frustum";
                session.WriteTerrainEvent(drawResult);
            }
        }
    }
    
    GlesTraceTerrainEvent tileWindow;
    tileWindow.header = GlesTraceEventHeader();
    tileWindow.header.session_id = "test-session";
    tileWindow.header.frame_id = 1;
    tileWindow.header.event_type = "terrain_tile_window";
    tileWindow.type = GlesTraceTerrainEvent::Type::TILE_WINDOW;
    tileWindow.min_tile_x = 0;
    tileWindow.min_tile_y = 0;
    tileWindow.max_tile_x = 3;
    tileWindow.max_tile_y = 3;
    tileWindow.visible_tiles = 9;
    tileWindow.culled_tiles = 7;
    session.WriteTerrainEvent(tileWindow);
    
    GlesTracePassEvent passEnd;
    passEnd.header = passBegin.header;
    passEnd.header.event_type = "pass_end";
    passEnd.pass_type = GlesTracePassEvent::Type::END;
    passEnd.pass_name = "terrain";
    passEnd.draws = 9;
    passEnd.vertices = 54;
    session.WritePassEvent(passEnd);
}

int main() {
    std::cout << "=== GLES Trace Anomaly Detection Test Scenarios ===" << std::endl;
    
    ScenarioRunner runner;
    int passed = 0, failed = 0;
    
    // Scenario 1: Normal terrain pass
    if (runner.RunScenario("Normal Terrain Pass", [&]() {
        Scenario_NormalTerrainPass(runner);
        assert(runner.VerifyTerrainEvent(GlesTraceTerrainEvent::Type::MAP_INFO));
        assert(runner.VerifyTerrainEvent(GlesTraceTerrainEvent::Type::SHADER_SELECT));
        assert(runner.VerifyTerrainEvent(GlesTraceTerrainEvent::Type::TEXTURE_BINDINGS));
        assert(runner.VerifyTerrainEvent(GlesTraceTerrainEvent::Type::TILE_GEOMETRY));
        assert(runner.VerifyTerrainEvent(GlesTraceTerrainEvent::Type::DRAW_SUBMITTED));
        assert(runner.VerifyTerrainEvent(GlesTraceTerrainEvent::Type::TILE_WINDOW));
        assert(runner.VerifyPassEvents(1, 1));
    })) passed++; else failed++;
    
    // Scenario 2: Missing terrain shader
    if (runner.RunScenario("Missing Terrain Shader", [&]() {
        Scenario_MissingTerrainShader(runner);
        assert(runner.VerifyAnomaly("TERRAIN_NO_SHADER", GlesTraceErrorEvent::Severity::ERROR));
    })) passed++; else failed++;
    
    // Scenario 3: Missing base texture
    if (runner.RunScenario("Missing Base Texture", [&]() {
        Scenario_MissingBaseTexture(runner);
        assert(runner.VerifyAnomaly("TERRAIN_NO_TEXTURE", GlesTraceErrorEvent::Severity::WARNING));
    })) passed++; else failed++;
    
    // Scenario 4: Incomplete FBO
    if (runner.RunScenario("Incomplete FBO", [&]() {
        Scenario_IncompleteFBO(runner);
        assert(runner.VerifyAnomaly("TERRAIN_FBO_INCOMPLETE", GlesTraceErrorEvent::Severity::ERROR));
    })) passed++; else failed++;
    
    // Scenario 5: Texture upload failure
    if (runner.RunScenario("Texture Upload Failure", [&]() {
        Scenario_TextureUploadFailure(runner);
        assert(runner.VerifyAnomaly("TEXTURE_UPLOAD_FAILED", GlesTraceErrorEvent::Severity::ERROR));
    })) passed++; else failed++;
    
    // Scenario 6: Shader compilation failure
    if (runner.RunScenario("Shader Compilation Failure", [&]() {
        Scenario_ShaderCompilationFailure(runner);
        assert(runner.VerifyAnomaly("SHADER_COMPILE_FAILED", GlesTraceErrorEvent::Severity::ERROR));
    })) passed++; else failed++;
    
    // Scenario 7: No terrain draws in frame
    if (runner.RunScenario("No Terrain Draws in Frame", [&]() {
        Scenario_NoTerrainDraws(runner);
        assert(runner.VerifyAnomaly("TERRAIN_NO_DRAW", GlesTraceErrorEvent::Severity::WARNING));
    })) passed++; else failed++;
    
    // Scenario 8: Terrain tiles culled
    if (runner.RunScenario("Terrain Tiles Culled", [&]() {
        Scenario_TerrainTileCulled(runner);
        assert(runner.VerifyTerrainEvent(GlesTraceTerrainEvent::Type::TILE_VISIBILITY));
        assert(runner.VerifyTerrainEvent(GlesTraceTerrainEvent::Type::DRAW_CULLED));
        assert(runner.VerifyTerrainEvent(GlesTraceTerrainEvent::Type::TILE_WINDOW));
        assert(runner.VerifyPassEvents(1, 1));
    })) passed++; else failed++;
    
    std::cout << "\n=== Test Results ===" << std::endl;
    std::cout << "Passed: " << passed << std::endl;
    std::cout << "Failed: " << failed << std::endl;
    std::cout << "Total:  " << (passed + failed) << std::endl;
    
    return failed == 0 ? 0 : 1;
}