// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** GLES Trace Configuration
**
** Reads environment variables controlling the trace system.  All values are read once at
** session start and cached.  The configuration is designed to be enabled without rebuilding
** the renderer - the environment variables can be set via adb shell setprop or in the
** launch intent.
*/

#pragma once

#ifndef GLESTRACECONFIG_H
#define GLESTRACECONFIG_H

#include <cstddef>
#include <cstdint>
#include <string>

struct GlesTraceConfig
{
    // Master enable
    bool Enabled = false;

    // Detail level: SUMMARY (aggregated) or DETAILED (every event)
    enum class Level { SUMMARY, DETAILED };
    Level TraceLevel = Level::SUMMARY;

    // Module enables
    bool TraceTerrain = false;
    bool TraceResources = false;
    bool TraceReadback = false;       // GPU readback - DISABLED by default (stalls GPU)
    bool TraceGpuTimers = false;      // Async GPU timer queries

    // Limits
    size_t MaxEvents = 100000;        // Ring buffer capacity per stream
    unsigned FrameInterval = 1;       // Sample every N frames (1 = every frame)

    // Output
    std::string SessionDirectory;     // Set at runtime to app internal storage path
    bool AutoRotateSessions = true;   // Rotate when size limit reached
    size_t MaxSessionSizeMB = 50;     // Per-session size limit
    unsigned MaxSessions = 5;         // Keep last N sessions

    // Terrain-specific
    unsigned TerrainReadbackInterval = 0;  // 0 = disabled, N = every N terrain draws
    unsigned TerrainReadbackMaxSamples = 5; // Max readback samples per session

    // Anomaly detection
    bool AnomalyDetection = true;
};

/// Reads all ZH_GLES_TRACE_* environment variables and populates config.
/// Called once at session initialization.
void GlesTrace_ReadConfig(GlesTraceConfig &config);

/// Returns a human-readable summary of the active configuration.
std::string GlesTrace_ConfigSummary(const GlesTraceConfig &config);

#endif // GLESTRACECONFIG_H