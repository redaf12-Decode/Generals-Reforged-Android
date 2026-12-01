// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The creation log for the GLES backend.  PosixDevice9Timing.cpp owns the same functions for the
// SDL_GPU backend, but it also owns the SDL_GPU timing counters; a GLES-only link must not pull that
// object in.  This is the same contract with no GPU object behind it.

#include "SdlCreationLog.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <stdlib.h>

#include <string>
#include <vector>

namespace {

bool asked()
{
        static int cached = -1;
        if (cached < 0) {
                const char *value = getenv("ZH_GPU_CREATION_LOG");
                cached = value != NULL && value[0] != '\0' && value[0] != '0' ? 1 : 0;
        }
        return cached != 0;
}

std::vector<std::string> &lines()
{
        static std::vector<std::string> kept;
        return kept;
}

} // namespace

bool Sdl_Creation_Log_Asked()
{
        return asked();
}

double Sdl_Now_Ms()
{
        return (double)SDL_GetTicksNS() / 1000000.0;
}

void Sdl_Creation_Log(const char *what, double started_ms, double took_ms, const char *detail)
{
        if (!asked()) {
                return;
        }
        char buffer[2048];
        snprintf(buffer, sizeof(buffer), "%8.3f ms +%7.3f ms %s%s%s", started_ms, took_ms,
                what != NULL ? what : "", detail != NULL ? ": " : "", detail != NULL ? detail : "");
        lines().push_back(buffer);
}

void Sdl_Creation_Log_Line(const char *line)
{
        if (asked() && line != NULL) {
                lines().push_back(line);
        }
}

void Sdl_Creation_Log_Trace(const char *what)
{
        if (asked() && what != NULL) {
                lines().push_back(std::string(what) + " (GLES)");
        }
}

void Sdl_Creation_Log_Flush()
{
        for (size_t index = 0; index < lines().size(); ++index) {
                fputs(lines()[index].c_str(), stderr);
                fputc('\n', stderr);
        }
        lines().clear();
}
