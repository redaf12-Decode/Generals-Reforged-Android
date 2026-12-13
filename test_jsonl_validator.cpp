// SPDX-License-Identifier: GPL-3.0-or-later
// Host-side JSONL trace validator for CI/CD integration

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <unordered_map>
#include <regex>
#include <cassert>

// Simple JSON parser for validation (not production use)
class JsonValidator {
public:
    struct ValidationResult {
        bool valid = true;
        std::vector<std::string> errors;
        std::vector<std::string> warnings;
        size_t eventCount = 0;
        std::unordered_map<std::string, size_t> eventTypeCounts;
        std::unordered_map<std::string, size_t> severityCounts;
    };
    
    static ValidationResult ValidateFile(const std::string &filepath) {
        ValidationResult result;
        std::ifstream file(filepath);
        if (!file.is_open()) {
            result.valid = false;
            result.errors.push_back("Cannot open file: " + filepath);
            return result;
        }
        
        std::string line;
        size_t lineNum = 0;
        while (std::getline(file, line)) {
            lineNum++;
            if (line.empty()) continue;
            
            result.eventCount++;
            if (!ValidateLine(line, lineNum, result)) {
                result.valid = false;
            }
        }
        
        return result;
    }
    
    static bool ValidateLine(const std::string &line, size_t lineNum, ValidationResult &result) {
        bool lineValid = true;
        
        // Check it's valid JSON (starts with {, ends with })
        if (line.empty() || line.front() != '{' || line.back() != '}') {
            result.errors.push_back("Line " + std::to_string(lineNum) + ": Not a valid JSON object");
            return false;
        }
        
        // Extract event_type
        std::string eventType = ExtractField(line, "event_type");
        if (eventType.empty()) {
            result.errors.push_back("Line " + std::to_string(lineNum) + ": Missing event_type field");
            lineValid = false;
        } else {
            result.eventTypeCounts[eventType]++;
        }
        
        // Extract session_id
        std::string sessionId = ExtractField(line, "session_id");
        if (sessionId.empty()) {
            result.warnings.push_back("Line " + std::to_string(lineNum) + ": Missing session_id field");
        }
        
        // Extract frame_id
        std::string frameIdStr = ExtractField(line, "frame_id");
        if (frameIdStr.empty()) {
            result.warnings.push_back("Line " + std::to_string(lineNum) + ": Missing frame_id field");
        }
        
        // Check for anomaly events and extract severity
        if (eventType == "anomaly") {
            std::string severity = ExtractField(line, "severity");
            if (!severity.empty()) {
                result.severityCounts[severity]++;
            }
            std::string ruleId = ExtractField(line, "rule_id");
            if (ruleId.empty()) {
                result.warnings.push_back("Line " + std::to_string(lineNum) + ": Anomaly missing rule_id");
            }
        }
        
        // Validate terrain events have required fields
        if (eventType.find("terrain_") == 0 || eventType.find("terrain") != std::string::npos) {
            std::string type = ExtractField(line, "type");
            if (type.empty()) {
                result.warnings.push_back("Line " + std::to_string(lineNum) + ": Terrain event missing type field");
            }
        }
        
        return lineValid;
    }
    
    static std::string ExtractField(const std::string &json, const std::string &field) {
        std::string pattern = "\"" + field + "\"\\s*:\\s*\"([^\"]*)\"";
        std::regex re(pattern);
        std::smatch match;
        if (std::regex_search(json, match, re)) {
            return match[1].str();
        }
        // Try numeric field
        pattern = "\"" + field + "\"\\s*:\\s*([0-9]+)";
        re = std::regex(pattern);
        if (std::regex_search(json, match, re)) {
            return match[1].str();
        }
        // Try boolean
        pattern = "\"" + field + "\"\\s*:\\s*(true|false)";
        re = std::regex(pattern);
        if (std::regex_search(json, match, re)) {
            return match[1].str();
        }
        return "";
    }
    
    static void PrintReport(const ValidationResult &result, const std::string &filepath) {
        std::cout << "\n=== JSONL Validation Report: " << filepath << " ===" << std::endl;
        std::cout << "Status: " << (result.valid ? "PASS" : "FAIL") << std::endl;
        std::cout << "Total Events: " << result.eventCount << std::endl;
        
        std::cout << "\nEvent Types:" << std::endl;
        for (const auto &[type, count] : result.eventTypeCounts) {
            std::cout << "  " << type << ": " << count << std::endl;
        }
        
        if (!result.severityCounts.empty()) {
            std::cout << "\nAnomaly Severities:" << std::endl;
            for (const auto &[sev, count] : result.severityCounts) {
                std::cout << "  " << sev << ": " << count << std::endl;
            }
        }
        
        if (!result.warnings.empty()) {
            std::cout << "\nWarnings (" << result.warnings.size() << "):" << std::endl;
            for (const auto &w : result.warnings) {
                std::cout << "  - " << w << std::endl;
            }
        }
        
        if (!result.errors.empty()) {
            std::cout << "\nErrors (" << result.errors.size() << "):" << std::endl;
            for (const auto &e : result.errors) {
                std::cout << "  - " << e << std::endl;
            }
        }
    }
};

// Generate sample trace file for testing
void GenerateSampleTrace(const std::string &filepath) {
    std::ofstream file(filepath);
    
    // Scene begin
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567890,"event_type":"scene_begin","scene_event_type":"created","scene_name":"main_menu","scene_source":"map_01"})" << "\n";
    
    // Frame begin
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567891,"event_type":"frame_begin","frame_type":"begin"})" << "\n";
    
    // Terrain pass begin
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567892,"event_type":"pass_begin","pass_type":"begin","pass_name":"terrain","program_id":42,"program_key":"terrain_base","fbo_id":1})" << "\n";
    
    // Terrain map info
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567893,"event_type":"terrain_map_info","type":"map_info","map_width":256,"map_height":256,"tile_size":32})" << "\n";
    
    // Terrain shader select
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567894,"event_type":"terrain_shader_select","type":"shader_select","terrain_program":42,"terrain_program_key":"terrain_base"})" << "\n";
    
    // Terrain texture bindings
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567895,"event_type":"terrain_texture_bindings","type":"texture_bindings","base_texture":1001,"detail_texture":1002,"lightmap_texture":1003,"shroud_texture":1004})" << "\n";
    
    // Tile draws (4 tiles)
    for (int i = 0; i < 4; i++) {
        file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567896,"event_type":"terrain_tile_geometry","type":"tile_geometry","tile_x":)" << i << R"(,"tile_y":0,"tile_vertex_count":6,"tile_index_count":6})" << "\n";
        file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567897,"event_type":"terrain_draw_result","type":"draw_submitted","tile_x":)" << i << R"(,"tile_y":0,"draw_result":"submitted","fbo_id":1,"fbo_has_depth":true,"fbo_has_stencil":false})" << "\n";
    }
    
    // Tile window
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567898,"event_type":"terrain_tile_window","type":"tile_window","min_tile_x":0,"min_tile_y":0,"max_tile_x":3,"max_tile_y":0,"visible_tiles":4,"culled_tiles":0})" << "\n";
    
    // Anomaly: missing texture
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567899,"event_type":"anomaly","severity":"warning","rule_id":"TERRAIN_NO_TEXTURE","anomaly_category":"terrain","pass_index":0,"event_ids":[1],"observed_values":"{\"base_texture\":0}","expected_condition":"Valid base texture bound","confidence":"medium"})" << "\n";
    
    // Pass end
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567900,"event_type":"pass_end","pass_type":"end","pass_name":"terrain","draws":4,"vertices":24})" << "\n";
    
    // Frame end
    file << R"({"session_id":"session-123","scene_id":1,"scene_generation":1,"frame_id":100,"thread_id":4660,"timestamp_ns":1234567901,"event_type":"frame_end","frame_type":"end","cpu_ms":16.67,"draws_submitted":100})" << "\n";
    
    // Session summary
    file << R"({"session_id":"session-123","scene_id":0,"scene_generation":0,"frame_id":0,"thread_id":0,"timestamp_ns":0,"event_type":"session_summary","total_frames":1000,"total_draws":500000,"terrain_draws":150000,"avg_frame_ms":16.67})" << "\n";
    
    file.close();
}

int main(int argc, char *argv[]) {
    std::cout << "=== GLES Trace JSONL Validator ===" << std::endl;
    
    if (argc > 1) {
        // Validate provided file
        for (int i = 1; i < argc; i++) {
            auto result = JsonValidator::ValidateFile(argv[i]);
            JsonValidator::PrintReport(result, argv[i]);
            if (!result.valid) {
                return 1;
            }
        }
        std::cout << "\nAll files validated successfully!" << std::endl;
        return 0;
    }
    
    // Generate and validate sample trace
    std::string sampleFile = "/tmp/sample_trace.jsonl";
    std::cout << "Generating sample trace: " << sampleFile << std::endl;
    GenerateSampleTrace(sampleFile);
    
    auto result = JsonValidator::ValidateFile(sampleFile);
    JsonValidator::PrintReport(result, sampleFile);
    
    if (!result.valid) {
        return 1;
    }
    
    std::cout << "\nSample trace validation: PASSED" << std::endl;
    
    // Test invalid JSON detection
    std::cout << "\nTesting invalid JSON detection..." << std::endl;
    std::ofstream badFile("/tmp/bad_trace.jsonl");
    badFile << "{ invalid json }" << "\n";
    badFile << "{\"event_type\":\"test\"}" << "\n";
    badFile.close();
    
    auto badResult = JsonValidator::ValidateFile("/tmp/bad_trace.jsonl");
    JsonValidator::PrintReport(badResult, "/tmp/bad_trace.jsonl");
    
    if (badResult.valid) {
        std::cerr << "ERROR: Should have detected invalid JSON!" << std::endl;
        return 1;
    }
    
    std::cout << "Invalid JSON detection: PASSED" << std::endl;
    
    std::cout << "\n=== All Validator Tests Passed ===" << std::endl;
    return 0;
}