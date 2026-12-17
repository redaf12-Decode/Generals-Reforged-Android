// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#include "GlesTraceConfig.h"

#include <cstdlib>
#include <cstring>
#include <sstream>

static bool ParseBool(const char *value, bool defaultValue)
{
    if (value == NULL || value[0] == '\0') {
        return defaultValue;
    }
    return value[0] != '0' && strcasecmp(value, "false") != 0;
}

static unsigned ParseUnsigned(const char *value, unsigned defaultValue)
{
    if (value == NULL || value[0] == '\0') {
        return defaultValue;
    }
    char *end = NULL;
    unsigned long parsed = strtoul(value, &end, 10);
    if (end == value || *end != '\0') {
        return defaultValue;
    }
    return parsed > 0xFFFFFFFFul ? 0xFFFFFFFFu : (unsigned)parsed;
}

static size_t ParseSizeT(const char *value, size_t defaultValue)
{
    if (value == NULL || value[0] == '\0') {
        return defaultValue;
    }
    char *end = NULL;
    unsigned long long parsed = strtoull(value, &end, 10);
    if (end == value || *end != '\0') {
        return defaultValue;
    }
    return parsed;
}

void GlesTrace_ReadConfig(GlesTraceConfig &config)
{
    config.Enabled = ParseBool(getenv("ZH_GLES_TRACE"), false);
    if (!config.Enabled) {
        return; // All other settings irrelevant when disabled
    }

    const char *level = getenv("ZH_GLES_TRACE_LEVEL");
    if (level != NULL && strcasecmp(level, "DETAILED") == 0) {
        config.TraceLevel = GlesTraceConfig::Level::DETAILED;
    }

    config.TraceTerrain = ParseBool(getenv("ZH_GLES_TRACE_TERRAIN"), false);
    config.TraceResources = ParseBool(getenv("ZH_GLES_TRACE_RESOURCES"), false);
    config.TraceReadback = ParseBool(getenv("ZH_GLES_TRACE_READBACK"), false);
    config.TraceGpuTimers = ParseBool(getenv("ZH_GLES_TRACE_GPU_TIMERS"), false);

    config.MaxEvents = ParseSizeT(getenv("ZH_GLES_TRACE_MAX_EVENTS"), 100000);
    config.FrameInterval = ParseUnsigned(getenv("ZH_GLES_TRACE_FRAME_INTERVAL"), 1);

    config.AutoRotateSessions = ParseBool(getenv("ZH_GLES_TRACE_AUTO_ROTATE"), true);
    config.MaxSessionSizeMB = ParseUnsigned(getenv("ZH_GLES_TRACE_MAX_SESSION_MB"), 50);
    config.MaxSessions = ParseUnsigned(getenv("ZH_GLES_TRACE_MAX_SESSIONS"), 5);

    config.TerrainReadbackInterval = ParseUnsigned(getenv("ZH_GLES_TRACE_TERRAIN_READBACK_INTERVAL"), 0);
    config.TerrainReadbackMaxSamples = ParseUnsigned(getenv("ZH_GLES_TRACE_TERRAIN_READBACK_MAX"), 5);

    config.AnomalyDetection = ParseBool(getenv("ZH_GLES_TRACE_ANOMALIES"), true);
}

std::string GlesTrace_ConfigSummary(const GlesTraceConfig &config)
{
    std::ostringstream oss;
    oss << "GLES_TRACE: enabled=" << (config.Enabled ? "yes" : "no");
    if (config.Enabled) {
        oss << " level=" << (config.TraceLevel == GlesTraceConfig::Level::DETAILED ? "DETAILED" : "SUMMARY");
        oss << " terrain=" << (config.TraceTerrain ? "yes" : "no");
        oss << " resources=" << (config.TraceResources ? "yes" : "no");
        oss << " readback=" << (config.TraceReadback ? "yes" : "no");
        oss << " gpu_timers=" << (config.TraceGpuTimers ? "yes" : "no");
        oss << " max_events=" << config.MaxEvents;
        oss << " frame_interval=" << config.FrameInterval;
        oss << " anomalies=" << (config.AnomalyDetection ? "yes" : "no");
    }
    return oss.str();
}