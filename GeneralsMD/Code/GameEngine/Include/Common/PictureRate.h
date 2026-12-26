/*
**	Copyright 2026 İlyas Akın
**	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Added 2026 for the Android port; see NOTICE.md and the git history.

#pragma once

// PictureRate.h
//
// How many pictures a second the engine's main loop may present, as one pure rule.
//
// The loop holds the rate for every renderer: the GLES device and the SDL_GPU/Vulkan one both
// present inside GameEngine::update() and return to GameEngine::execute(), which is where the wait
// is.  A device-side copy of the rule is therefore never able to raise the rate and always able to
// break the cases the player (or a benchmark) asked to be uncapped: the GLES device had one that
// held 60 whatever Options said, so FrameRateLimit=Off and -noFPSLimit still ran at 60 there and
// only there.  It lives here, plain C++ with no engine type, so the whole matrix can be tested on a
// host without a display: Test_Picture_Rate's cases are this rule's, not a copy of it.

/** Everything the picture rate depends on, none of it read from the engine here. */
struct PictureRateLimit
{
        bool noCap;             ///< -noFPSLimit: every pass the machine can make
        bool headless;          ///< -headless: no display to pace
        bool turbo;             ///< -turbo: a logic frame a pass (and a replay's fast-forward)
        bool fastPass;          ///< the last pass ran a logic frame a pass: -video, a fast replay

        bool inGame;            ///< a match is running
        bool inShell;           ///< the shell map is the game (menus)

        int optionFps;          ///< frameRateLimitForLevel(FrameRateLimit): 0 is Off
        int logicFps;           ///< the simulation's own rate; the picture never goes under it
        int shellCap;           ///< the rate Off leaves the shell and the menus at
};

/** The rate in pictures a second, 0 for "no cap".
        *
        * Off is uncapped in a match and capped at the shell's rate everywhere else: the main menu
        * draws next to nothing and ran a card hottest when it was left uncapped (GitHub #153).  A
        * chosen limit applies in both places.  The result is never under the logic's own rate, so a
        * picture per tick is always available; the logic paces itself on the wall clock and catches
        * up inside a pass, and a wait out here moves none of that.
        *
        * The uncapped switches win over everything, including the shell's floor: a benchmark that
        * asks for every pass it can get must not be paced by a menu. */
inline int Picture_Rate_For( const PictureRateLimit &limit )
{
        if (limit.noCap || limit.headless || limit.turbo || limit.fastPass)
                return 0;

        int fps = limit.optionFps;
        if (fps == 0 && (!limit.inGame || limit.inShell))
                fps = limit.shellCap;
        if (fps > 0 && fps < limit.logicFps)
                fps = limit.logicFps;
        return fps;
}
