// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The launcher's graphics test: the selected backend's real device, on a real SDL window, with a
** real draw and a real present.
**
** Both backends answer through the same engine path the game uses:
**
**   Direct3DCreate9 -> CreateDevice -> Clear -> BeginScene -> SetFVF -> DrawPrimitiveUP -> EndScene -> Present
**
** so a pass means the engine's rendering calls reached that backend, not that a library loaded.
** The test runs in the game's own process and on SDL's own thread, before gameplay starts, and
** writes its report to the launcher's config directory; the launcher reads it back.
*/

#pragma once

#ifndef GRAPHICSPROBE_H
#define GRAPHICSPROBE_H

#include <string>

/// Runs the named backend ("vulkan" or "gles") through a real device, draw and present on a test
/// window.  The report's first line is "PASS" or "FAIL"; a failure names the stage and the error.
/// Safe to call once per process, before the game's own window exists.
std::string Graphics_Probe_Run(const char *backend);

/// Where a probe's report is written: <app storage>/config/graphics-probe-<backend>.txt.  Empty
/// when there is no application storage.
std::string Graphics_Probe_Path(const std::string &app_storage, const char *backend);

#endif // GRAPHICSPROBE_H
