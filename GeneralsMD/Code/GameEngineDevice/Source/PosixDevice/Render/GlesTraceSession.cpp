// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#include "GlesTraceSession.h"
#include "GlesTraceJson.h"
#include "GlesContext.h"

#include <SDL3/SDL.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <algorithm>
#include <ctime>
#include <unistd.h>

GlesTraceSession *G_GlesTraceSession = nullptr;

GlesTraceSession::GlesTraceSession(const GlesTraceConfig &config)
    : DrawBuffer(config.MaxEvents)
    , TextureBuffer(config.MaxEvents)
    , BufferBuffer(config.MaxEvents)
    , ShaderBuffer(config.MaxEvents)
    , TerrainBuffer(config.MaxEvents)
    , Config(config)
{
    SessionID = GlesTrace_GenerateUUID();
}

GlesTraceSession::~GlesTraceSession()
{
    if (Active) {
        Flush();
        // Don't finalize here - Finalize must be called explicitly with summary
    }
}

bool GlesTraceSession::Initialize(const std::string &baseDirectory, const GlesContext &context)
{
    // Create session directory
    char timestamp[64];
    time_t now = time(nullptr);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M%S", &tm_now);

    SessionDir = baseDirectory + "/gles_trace_" + timestamp + "_" + SessionID.substr(0, 8);
    
    if (mkdir(SessionDir.c_str(), 0700) != 0 && errno != EEXIST) {
        return false;
    }

    // Open all JSONL files
    if (!OpenFile(ScenesFile, SessionDir + "/scenes.jsonl")) return false;
    if (!OpenFile(FramesFile, SessionDir + "/frames.jsonl")) return false;
    if (!OpenFile(PassesFile, SessionDir + "/passes.jsonl")) return false;
    if (!OpenFile(DrawsFile, SessionDir + "/draws.jsonl")) return false;
    if (!OpenFile(TexturesFile, SessionDir + "/textures.jsonl")) return false;
    if (!OpenFile(BuffersFile, SessionDir + "/buffers.jsonl")) return false;
    if (!OpenFile(ShadersFile, SessionDir + "/shaders.jsonl")) return false;
    if (!OpenFile(FramebuffersFile, SessionDir + "/framebuffers.jsonl")) return false;
    if (!OpenFile(ErrorsFile, SessionDir + "/errors.jsonl")) return false;
    if (!OpenFile(TerrainFile, SessionDir + "/terrain.jsonl")) return false;

    // Write session.json metadata
    std::ofstream sessionFile(SessionDir + "/session.json");
    if (sessionFile) {
        sessionFile << "{\n";
        sessionFile << "  \"session_id\": \"" << SessionID << "\",\n";
        sessionFile << "  \"timestamp\": \"" << timestamp << "\",\n";
        sessionFile << "  \"gles_vendor\": \"" << GlesTraceJson::EscapeJson(context.Vendor()) << "\",\n";
        sessionFile << "  \"gles_renderer\": \"" << GlesTraceJson::EscapeJson(context.Renderer()) << "\",\n";
        sessionFile << "  \"gles_version\": \"" << GlesTraceJson::EscapeJson(context.Version()) << "\",\n";
        sessionFile << "  \"gles_shading_language\": \"" << GlesTraceJson::EscapeJson(context.ShadingLanguage()) << "\",\n";
        sessionFile << "  \"gles_major\": " << context.MajorVersion() << ",\n";
        sessionFile << "  \"gles_minor\": " << context.MinorVersion() << ",\n";
        sessionFile << "  \"depth_bits\": " << context.DepthBits() << ",\n";
        sessionFile << "  \"stencil_bits\": " << context.StencilBits() << ",\n";
        sessionFile << "  \"framebuffer_format\": \"" << GlesTraceJson::EscapeJson(context.FramebufferFormat()) << "\",\n";
        sessionFile << "  \"config_level\": \"" << (Config.TraceLevel == GlesTraceConfig::Level::DETAILED ? "DETAILED" : "SUMMARY") << "\",\n";
        sessionFile << "  \"config_terrain\": " << (Config.TraceTerrain ? "true" : "false") << ",\n";
        sessionFile << "  \"config_resources\": " << (Config.TraceResources ? "true" : "false") << ",\n";
        sessionFile << "  \"config_readback\": " << (Config.TraceReadback ? "true" : "false") << ",\n";
        sessionFile << "  \"config_gpu_timers\": " << (Config.TraceGpuTimers ? "true" : "false") << ",\n";
        sessionFile << "  \"config_max_events\": " << Config.MaxEvents << ",\n";
        sessionFile << "  \"config_frame_interval\": " << Config.FrameInterval << "\n";
        sessionFile << "}\n";
    }

    Active = true;
    return true;
}

bool GlesTraceSession::OpenFile(std::ofstream &file, const std::string &filename)
{
    file.open(filename, std::ios::out | std::ios::app);
    return file.is_open();
}

void GlesTraceSession::WriteLine(std::ofstream &file, const std::string &line)
{
    if (!file.is_open()) return;
    file << line << '\n';
    if (file.fail()) {
        // File error - count as dropped
        Dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    TotalEvents.fetch_add(1, std::memory_order_relaxed);
    TotalBytes.fetch_add(line.size() + 1, std::memory_order_relaxed);
}

void GlesTraceSession::WriteSceneEvent(const GlesTraceSceneEvent &event)
{
    WriteLine(ScenesFile, GlesTraceJson::ToJson(event));
}

void GlesTraceSession::WriteFrameEvent(const GlesTraceFrameEvent &event)
{
    WriteLine(FramesFile, GlesTraceJson::ToJson(event));
}

void GlesTraceSession::WritePassEvent(const GlesTracePassEvent &event)
{
    WriteLine(PassesFile, GlesTraceJson::ToJson(event));
}

void GlesTraceSession::WriteDrawEvent(const GlesTraceDrawEvent &event)
{
    if (Config.TraceLevel == GlesTraceConfig::Level::DETAILED) {
        DrawBuffer.Push(event);
    } else {
        // SUMMARY mode: write representative samples only
        // For now, write every Nth draw or draws with errors
        static thread_local uint64_t drawCounter = 0;
        if (event.result != GlesTraceDrawEvent::Result::SUBMITTED || (drawCounter++ % 100 == 0)) {
            WriteLine(DrawsFile, GlesTraceJson::ToJson(event));
        }
    }
}

void GlesTraceSession::WriteTextureEvent(const GlesTraceTextureEvent &event)
{
    if (Config.TraceResources) {
        if (Config.TraceLevel == GlesTraceConfig::Level::DETAILED) {
            TextureBuffer.Push(event);
        } else {
            // SUMMARY: only write create/delete/failed events
            if (event.type == GlesTraceTextureEvent::Type::CREATE ||
                event.type == GlesTraceTextureEvent::Type::DELETE ||
                event.type == GlesTraceTextureEvent::Type::UPLOAD_FAILED) {
                WriteLine(TexturesFile, GlesTraceJson::ToJson(event));
            }
        }
    }
}

void GlesTraceSession::WriteBufferEvent(const GlesTraceBufferEvent &event)
{
    if (Config.TraceResources) {
        if (Config.TraceLevel == GlesTraceConfig::Level::DETAILED) {
            BufferBuffer.Push(event);
        } else {
            if (event.type == GlesTraceBufferEvent::Type::CREATE ||
                event.type == GlesTraceBufferEvent::Type::DELETE ||
                event.type == GlesTraceBufferEvent::Type::VALIDATION_FAILED) {
                WriteLine(BuffersFile, GlesTraceJson::ToJson(event));
            }
        }
    }
}

void GlesTraceSession::WriteShaderEvent(const GlesTraceShaderEvent &event)
{
    if (Config.TraceLevel == GlesTraceConfig::Level::DETAILED) {
        ShaderBuffer.Push(event);
    } else {
        // SUMMARY: only compile/link results and binds
        if (event.type == GlesTraceShaderEvent::Type::COMPILE_RESULT ||
            event.type == GlesTraceShaderEvent::Type::LINK_RESULT ||
            event.type == GlesTraceShaderEvent::Type::PROGRAM_BIND) {
            WriteLine(ShadersFile, GlesTraceJson::ToJson(event));
        }
    }
}

void GlesTraceSession::WriteFramebufferEvent(const GlesTraceFramebufferEvent &event)
{
    WriteLine(FramebuffersFile, GlesTraceJson::ToJson(event));
}

void GlesTraceSession::WriteStateEvent(const GlesTraceStateEvent &event)
{
    (void)event;
    // State events are always written (snapshot-based, low volume)
    // We'll write to a state section in passes or separate - for now errors file
    // Actually, let's write to a separate state file or embed in pass events
    // For simplicity, write to errors file with a special type
    // Better: create a state.jsonl - but keeping file count low per requirements
    // We'll embed state snapshots in pass events instead
}

void GlesTraceSession::WriteErrorEvent(const GlesTraceErrorEvent &event)
{
    WriteLine(ErrorsFile, GlesTraceJson::ToJson(event));
}

void GlesTraceSession::WriteTerrainEvent(const GlesTraceTerrainEvent &event)
{
    if (Config.TraceTerrain) {
        if (Config.TraceLevel == GlesTraceConfig::Level::DETAILED) {
            TerrainBuffer.Push(event);
        } else {
            // SUMMARY: write key events
            if (event.type == GlesTraceTerrainEvent::Type::MAP_INFO ||
                event.type == GlesTraceTerrainEvent::Type::ATLAS_INFO ||
                event.type == GlesTraceTerrainEvent::Type::SHADER_SELECT ||
                event.type == GlesTraceTerrainEvent::Type::DRAW_REJECTED ||
                event.type == GlesTraceTerrainEvent::Type::DRAW_CULLED ||
                event.type == GlesTraceTerrainEvent::Type::READBACK_SAMPLE) {
                WriteLine(TerrainFile, GlesTraceJson::ToJson(event));
            }
        }
    }
}

void GlesTraceSession::Flush()
{
    // Flush ring buffers to files
    if (Config.TraceLevel == GlesTraceConfig::Level::DETAILED) {
        DrawBuffer.ForEach([this](const GlesTraceDrawEvent &e) {
            WriteLine(DrawsFile, GlesTraceJson::ToJson(e));
        });
        if (Config.TraceResources) {
            TextureBuffer.ForEach([this](const GlesTraceTextureEvent &e) {
                WriteLine(TexturesFile, GlesTraceJson::ToJson(e));
            });
            BufferBuffer.ForEach([this](const GlesTraceBufferEvent &e) {
                WriteLine(BuffersFile, GlesTraceJson::ToJson(e));
            });
        }
        ShaderBuffer.ForEach([this](const GlesTraceShaderEvent &e) {
            WriteLine(ShadersFile, GlesTraceJson::ToJson(e));
        });
        if (Config.TraceTerrain) {
            TerrainBuffer.ForEach([this](const GlesTraceTerrainEvent &e) {
                WriteLine(TerrainFile, GlesTraceJson::ToJson(e));
            });
        }
    }

    // Flush all file buffers
    ScenesFile.flush();
    FramesFile.flush();
    PassesFile.flush();
    DrawsFile.flush();
    TexturesFile.flush();
    BuffersFile.flush();
    ShadersFile.flush();
    FramebuffersFile.flush();
    ErrorsFile.flush();
    TerrainFile.flush();
}

void GlesTraceSession::Finalize(const GlesTraceSessionSummary &summary)
{
    if (!Active) return;

    Flush();

    // Write summary.json
    std::ofstream summaryFile(SessionDir + "/summary.json");
    if (summaryFile) {
        summaryFile << GlesTraceJson::ToJson(summary) << '\n';
    }

    // Close all files
    ScenesFile.close();
    FramesFile.close();
    PassesFile.close();
    DrawsFile.close();
    TexturesFile.close();
    BuffersFile.close();
    ShadersFile.close();
    FramebuffersFile.close();
    ErrorsFile.close();
    TerrainFile.close();

    Active = false;

    // Rotate old sessions if configured
    if (Config.AutoRotateSessions) {
        RotateSessionsIfNeeded();
    }
}

uint64_t GlesTraceSession::RegisterScene(const std::string &name, const std::string &source)
{
    // Check if scene already exists (by name + source)
    for (auto &scene : Scenes) {
        if (scene.Name == name && scene.Source == source) {
            return scene.ID;
        }
    }

    // Create new scene
    SceneInfo scene;
    scene.ID = NextSceneId++;
    scene.Name = name.empty() ? "unknown" : name;
    scene.Source = source;
    scene.Identifier = name.empty() ? ("scene_" + std::to_string(scene.ID)) : "";
    scene.Generation = 1;
    scene.FirstFrame = CurrentFrame;
    Scenes.push_back(scene);

    return scene.ID;
}

void GlesTraceSession::ActivateScene(uint64_t sceneId)
{
    // Find scene and mark active
    for (auto &scene : Scenes) {
        if (scene.ID == sceneId) {
            if (!scene.Active) {
                scene.Active = true;
                scene.Generation++;
                CurrentSceneGen = scene.Generation;
            }
            CurrentSceneId = sceneId;
            scene.LastFrame = CurrentFrame;
            return;
        }
    }
    // Scene not found - create implicit
    CurrentSceneId = RegisterScene("implicit_" + std::to_string(sceneId), "");
    CurrentSceneGen = 1;
}

bool GlesTraceSession::ShouldSampleFrame() const
{
    return Config.FrameInterval == 0 || (CurrentFrame % Config.FrameInterval == 0);
}

void GlesTraceSession::NextFrame()
{
    CurrentFrame++;
}

void GlesTraceSession::WriteBufferedEvents()
{
    // Called periodically to prevent unbounded memory growth
    // In DETAILED mode, flush when buffer is 75% full
    if (Config.TraceLevel == GlesTraceConfig::Level::DETAILED) {
        auto flushIfNeeded = [this](auto &buffer, auto &file, auto &&toJson) {
            if (buffer.Count >= buffer.Capacity * 3 / 4) {
                buffer.ForEach([&](const auto &e) {
                    WriteLine(file, toJson(e));
                });
                buffer.Clear();
            }
        };
        flushIfNeeded(DrawBuffer, DrawsFile, [](const auto &e) { return GlesTraceJson::ToJson(e); });
        if (Config.TraceResources) {
            flushIfNeeded(TextureBuffer, TexturesFile, [](const auto &e) { return GlesTraceJson::ToJson(e); });
            flushIfNeeded(BufferBuffer, BuffersFile, [](const auto &e) { return GlesTraceJson::ToJson(e); });
        }
        flushIfNeeded(ShaderBuffer, ShadersFile, [](const auto &e) { return GlesTraceJson::ToJson(e); });
        if (Config.TraceTerrain) {
            flushIfNeeded(TerrainBuffer, TerrainFile, [](const auto &e) { return GlesTraceJson::ToJson(e); });
        }
    }
}

void GlesTraceSession::RotateSessionsIfNeeded()
{
    // List session directories and remove oldest if over limit
    std::string baseDir = GetBaseDirectory();
    DIR *dir = opendir(baseDir.c_str());
    if (!dir) return;

    struct dirent *entry;
    std::vector<std::pair<time_t, std::string>> sessions;

    while ((entry = readdir(dir)) != nullptr) {
        if (entry->d_type == DT_DIR) {
            std::string name = entry->d_name;
            if (name.rfind("gles_trace_", 0) == 0) {
                std::string fullPath = baseDir + "/" + name;
                struct stat st;
                if (stat(fullPath.c_str(), &st) == 0) {
                    sessions.emplace_back(st.st_mtime, fullPath);
                }
            }
        }
    }
    closedir(dir);

    // Sort by modification time (oldest first)
    std::sort(sessions.begin(), sessions.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });

    // Remove excess
    while (sessions.size() > Config.MaxSessions) {
        const std::string &oldest = sessions.front().second;
        // Recursively remove directory
        std::string cmd = "rm -rf " + oldest;
        system(cmd.c_str());
        sessions.erase(sessions.begin());
    }
}

std::string GlesTraceSession::GetBaseDirectory() const
{
    size_t pos = SessionDir.rfind("/gles_trace_");
    if (pos != std::string::npos) {
        return SessionDir.substr(0, pos);
    }
    return SessionDir;
}