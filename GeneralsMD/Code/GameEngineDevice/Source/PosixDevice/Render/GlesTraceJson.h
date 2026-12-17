// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** GLES Trace JSONL Serialization
**
** Pure C++ JSON serialization for trace events.  No external dependencies.
** Every line is valid JSON with stable field names.
*/

#pragma once

#ifndef GLESTRACEJSON_H
#define GLESTRACEJSON_H

#include "GlesTraceTypes.h"

#include <string>
#include <vector>
#include <sstream>
#include <iomanip>

namespace GlesTraceJson
{

/// Escapes a string for JSON
std::string EscapeJson(const std::string &input);

/// Writes a JSON object start
void WriteObjectStart(std::ostream &os);

/// Writes a JSON object end
void WriteObjectEnd(std::ostream &os);

/// Writes a key-value pair (string value)
void WriteString(std::ostream &os, const char *key, const std::string &value, bool first = false);

/// Writes a key-value pair (numeric value)
template<typename T>
void WriteNumber(std::ostream &os, const char *key, T value, bool first = false)
{
    if (!first) os << ',';
    os << '"' << key << "\":" << value;
}

/// Writes a key-value pair (bool value)
void WriteBool(std::ostream &os, const char *key, bool value, bool first = false);

/// Writes a key-value pair (array of numbers)
template<typename T>
void WriteArray(std::ostream &os, const char *key, const T *values, size_t count, bool first = false)
{
    if (!first) os << ',';
    os << '"' << key << "\":[";
    for (size_t i = 0; i < count; ++i) {
        if (i > 0) os << ',';
        os << values[i];
    }
    os << ']';
}

/// Writes a key-value pair (vector of strings)
void WriteStringArray(std::ostream &os, const char *key, const std::vector<std::string> &values, bool first = false);

/// Writes a key-value pair (optional string, omits if empty)
void WriteOptionalString(std::ostream &os, const char *key, const std::string &value, bool first = false);

/// Writes a key-value pair (optional number, omits if zero and omitZero=true)
template<typename T>
void WriteOptionalNumber(std::ostream &os, const char *key, T value, bool first = false, bool omitZero = true)
{
    if (omitZero && value == 0) return;
    WriteNumber(os, key, value, first);
}

/// Writes common header fields
void WriteHeader(std::ostream &os, const GlesTraceEventHeader &header);

/// Scene event
std::string ToJson(const GlesTraceSceneEvent &event);

/// Frame event
std::string ToJson(const GlesTraceFrameEvent &event);

/// Pass event
std::string ToJson(const GlesTracePassEvent &event);

/// Draw event
std::string ToJson(const GlesTraceDrawEvent &event);

/// Texture event
std::string ToJson(const GlesTraceTextureEvent &event);

/// Buffer event
std::string ToJson(const GlesTraceBufferEvent &event);

/// Shader event
std::string ToJson(const GlesTraceShaderEvent &event);

/// Framebuffer event
std::string ToJson(const GlesTraceFramebufferEvent &event);

/// State event
std::string ToJson(const GlesTraceStateEvent &event);

/// Error/Anomaly event
std::string ToJson(const GlesTraceErrorEvent &event);

/// Terrain event
std::string ToJson(const GlesTraceTerrainEvent &event);

/// Session summary
std::string ToJson(const GlesTraceSessionSummary &summary);

} // namespace GlesTraceJson

#endif // GLESTRACEJSON_H