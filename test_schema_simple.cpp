// SPDX-License-Identifier: GPL-3.0-or-later
// Simple schema validation test - compile only

#include "GlesTraceTypes.h"
#include "GlesTraceJson.h"

int main() {
    // Test that all event types can be constructed and serialized
    // This is a compile-time test - if it compiles, the schema is valid
    
    // Common header
    GlesTraceEventHeader header;
    header.session_id = "test";
    header.event_type = "test";
    
    // Scene event
    GlesTraceSceneEvent sceneEvent;
    sceneEvent.header = header;
    sceneEvent.scene_event_type = GlesTraceSceneEventType::CREATED;
    (void)GlesTraceJson::ToJson(sceneEvent);
    
    // Frame event
    GlesTraceFrameEvent frameEvent;
    frameEvent.header = header;
    frameEvent.frame_type = GlesTraceFrameEvent::Type::BEGIN;
    (void)GlesTraceJson::ToJson(frameEvent);
    
    // Pass event
    GlesTracePassEvent passEvent;
    passEvent.header = header;
    passEvent.pass_type = GlesTracePassEvent::Type::BEGIN;
    (void)GlesTraceJson::ToJson(passEvent);
    
    // Draw event
    GlesTraceDrawEvent drawEvent;
    drawEvent.header = header;
    drawEvent.result = GlesTraceDrawEvent::Result::SUBMITTED;
    (void)GlesTraceJson::ToJson(drawEvent);
    
    // Texture event
    GlesTraceTextureEvent texEvent;
    texEvent.header = header;
    texEvent.type = GlesTraceTextureEvent::Type::CREATE;
    (void)GlesTraceJson::ToJson(texEvent);
    
    // Buffer event
    GlesTraceBufferEvent bufEvent;
    bufEvent.header = header;
    bufEvent.type = GlesTraceBufferEvent::Type::CREATE;
    (void)GlesTraceJson::ToJson(bufEvent);
    
    // Shader event
    GlesTraceShaderEvent shaderEvent;
    shaderEvent.header = header;
    shaderEvent.type = GlesTraceShaderEvent::Type::COMPILE_START;
    (void)GlesTraceJson::ToJson(shaderEvent);
    
    // Framebuffer event
    GlesTraceFramebufferEvent fboEvent;
    fboEvent.header = header;
    fboEvent.type = GlesTraceFramebufferEvent::Type::CREATE;
    (void)GlesTraceJson::ToJson(fboEvent);
    
    // State event
    GlesTraceStateEvent stateEvent;
    stateEvent.header = header;
    stateEvent.type = GlesTraceStateEvent::Type::SNAPSHOT;
    (void)GlesTraceJson::ToJson(stateEvent);
    
    // Error event
    GlesTraceErrorEvent errorEvent;
    errorEvent.header = header;
    errorEvent.severity = GlesTraceErrorEvent::Severity::ERROR;
    (void)GlesTraceJson::ToJson(errorEvent);
    
    // Terrain event
    GlesTraceTerrainEvent terrainEvent;
    terrainEvent.header = header;
    terrainEvent.type = GlesTraceTerrainEvent::Type::MAP_INFO;
    (void)GlesTraceJson::ToJson(terrainEvent);
    
    // Session summary
    GlesTraceSessionSummary summary;
    summary.header = header;
    (void)GlesTraceJson::ToJson(summary);
    
    return 0;
}