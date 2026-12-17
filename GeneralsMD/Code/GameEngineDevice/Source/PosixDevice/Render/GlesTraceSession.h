// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** GLES Trace Session Manager
**
** Manages the trace session lifecycle: directory creation, JSONL file writers,
** ring buffers for bounded memory usage, session rotation, and final summary.
** Thread-safe for the render thread (single writer).
*/

#pragma once

#ifndef GLESTRACESESSION_H
#define GLESTRACESESSION_H

#include "GlesTraceConfig.h"
#include "GlesTraceTypes.h"
#include "GlesContext.h"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <deque>
#include <atomic>
#include <functional>

class GlesTraceSession
{
public:
    explicit GlesTraceSession(const GlesTraceConfig &config);
    ~GlesTraceSession();

    // Non-copyable, movable
    GlesTraceSession(const GlesTraceSession&) = delete;
    GlesTraceSession& operator=(const GlesTraceSession&) = delete;
    GlesTraceSession(GlesTraceSession&&) = default;
    GlesTraceSession& operator=(GlesTraceSession&&) = default;

    /// Initialize the session: create directory, open files, write session.json
    bool Initialize(const std::string &baseDirectory, const GlesContext &context);

    /// Check if session is active and ready
    bool IsActive() const { return Active; }

    /// Get the session ID
    const std::string& SessionId() const { return SessionID; }

    /// Get the session directory path
    const std::string& SessionDirectory() const { return SessionDir; }

    /// The configuration the session was created with
    const GlesTraceConfig& GetConfig() const { return Config; }

    /// How many scenes have been registered
    size_t SceneCount() const { return Scenes.size(); }

    // --- Event Writing ---

    /// Write a scene event (always written, not buffered)
    void WriteSceneEvent(const GlesTraceSceneEvent &event);

    /// Write a frame event (always written)
    void WriteFrameEvent(const GlesTraceFrameEvent &event);

    /// Write a pass event (always written)
    void WritePassEvent(const GlesTracePassEvent &event);

    /// Write a draw event (buffered in ring buffer based on detail level)
    void WriteDrawEvent(const GlesTraceDrawEvent &event);

    /// Write a texture event (buffered if resources enabled)
    void WriteTextureEvent(const GlesTraceTextureEvent &event);

    /// Write a buffer event (buffered if resources enabled)
    void WriteBufferEvent(const GlesTraceBufferEvent &event);

    /// Write a shader event (buffered)
    void WriteShaderEvent(const GlesTraceShaderEvent &event);

    /// Write a framebuffer event (always written)
    void WriteFramebufferEvent(const GlesTraceFramebufferEvent &event);

    /// Write a state event (snapshot-based)
    void WriteStateEvent(const GlesTraceStateEvent &event);

    /// Write an error/anomaly event (always written)
    void WriteErrorEvent(const GlesTraceErrorEvent &event);

    /// Write a terrain event (buffered if terrain enabled)
    void WriteTerrainEvent(const GlesTraceTerrainEvent &event);

    /// Flush all buffered events to disk
    void Flush();

    /// Write buffered events once their ring buffer is nearly full
    void WriteBufferedEvents();

    /// Finalize session: write summary.json, close files, rotate if needed
    void Finalize(const GlesTraceSessionSummary &summary);

    // --- Session Statistics ---

    uint64_t TotalEventsWritten() const { return TotalEvents.load(); }
    uint64_t TotalBytesWritten() const { return TotalBytes.load(); }
    uint64_t DroppedEvents() const { return Dropped.load(); }

    // --- Scene Registry ---

    /// Register a new scene or get existing scene ID
    uint64_t RegisterScene(const std::string &name, const std::string &source = "");

    /// Mark scene as active for current frame
    void ActivateScene(uint64_t sceneId);

    /// Get current active scene ID
    uint64_t ActiveSceneId() const { return CurrentSceneId; }

    /// Get current scene generation
    uint32_t CurrentSceneGeneration() const { return CurrentSceneGen; }

    /// Increment frame counter
    void NextFrame();

    /// Get current frame ID
    uint64_t CurrentFrameId() const { return CurrentFrame; }

    /// Should we sample this frame based on interval?
    bool ShouldSampleFrame() const;

private:
    // Ring buffer for buffered events
    template<typename T>
    struct RingBuffer
    {
        std::vector<T> Buffer;
        size_t Capacity;
        size_t Head = 0;
        size_t Count = 0;
        bool Full = false;

        RingBuffer() = default;
        explicit RingBuffer(size_t cap) : Buffer(cap), Capacity(cap) {}

        void Push(const T &item)
        {
            if (Capacity == 0) return;
            Buffer[Head] = item;
            Head = (Head + 1) % Capacity;
            if (Count < Capacity) {
                ++Count;
            } else {
                Full = true;
            }
        }

        template<typename F>
        void ForEach(F &&func) const
        {
            if (Count == 0) return;
            size_t start = Full ? Head : 0;
            for (size_t i = 0; i < Count; ++i) {
                size_t idx = (start + i) % Capacity;
                func(Buffer[idx]);
            }
        }

        void Clear() { Head = 0; Count = 0; Full = false; }
    };

    // File writers
    std::ofstream ScenesFile;
    std::ofstream FramesFile;
    std::ofstream PassesFile;
    std::ofstream DrawsFile;
    std::ofstream TexturesFile;
    std::ofstream BuffersFile;
    std::ofstream ShadersFile;
    std::ofstream FramebuffersFile;
    std::ofstream ErrorsFile;
    std::ofstream TerrainFile;

    // Ring buffers (only used in DETAILED mode or when enabled)
    RingBuffer<GlesTraceDrawEvent> DrawBuffer;
    RingBuffer<GlesTraceTextureEvent> TextureBuffer;
    RingBuffer<GlesTraceBufferEvent> BufferBuffer;
    RingBuffer<GlesTraceShaderEvent> ShaderBuffer;
    RingBuffer<GlesTraceTerrainEvent> TerrainBuffer;

    // Session metadata
    std::string SessionID;
    std::string SessionDir;
    GlesTraceConfig Config;
    bool Active = false;

    // Scene registry
    struct SceneInfo
    {
        uint64_t ID = 0;
        std::string Name;
        std::string Source;
        std::string Identifier; // Stable runtime ID
        uint32_t Generation = 0;
        uint64_t FirstFrame = 0;
        uint64_t LastFrame = 0;
        bool Active = false;
    };
    std::vector<SceneInfo> Scenes;
    uint64_t NextSceneId = 1;
    uint64_t CurrentSceneId = 0;
    uint32_t CurrentSceneGen = 0;
    uint64_t CurrentFrame = 0;

    // Statistics
    std::atomic<uint64_t> TotalEvents{0};
    std::atomic<uint64_t> TotalBytes{0};
    std::atomic<uint64_t> Dropped{0};

    // Helpers
    bool OpenFile(std::ofstream &file, const std::string &filename);
    void WriteLine(std::ofstream &file, const std::string &line);
    void RotateSessionsIfNeeded();
    std::string GetBaseDirectory() const;
};

/// Global session accessor (set by GlesDevice9 on init)
extern GlesTraceSession *G_GlesTraceSession;

/// Get the global session (may be null if tracing disabled)
inline GlesTraceSession* GlesTrace_GetSession() { return G_GlesTraceSession; }

/// Check if tracing is active
inline bool GlesTrace_IsActive() { return G_GlesTraceSession != nullptr && G_GlesTraceSession->IsActive(); }

#endif // GLESTRACESESSION_H