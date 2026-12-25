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
/*
 * Common/PictureRate.h - the one picture-rate rule, checked without a device.
 *
 * Why this is worth a test rather than a reading: the rule has five inputs and four early exits, and
 * each branch was added for a complaint that reads the same in a log ("the game is not using my
 * refresh rate" / "the menu locks my FPS" / "the benchmark is capped").  A second copy of it in a
 * renderer is exactly how the GLES device came to hold 60 with FrameRateLimit=Off and -noFPSLimit,
 * so the cases below are the contract both backends present at.
 *
 * The numbers are the real catalogue's (OptionsCatalog.cpp): Off=0, 240, 180, 165, 144, 120, 60, and
 * the phone's 30.
 */
#include "test_harness.h"
#include "Common/PictureRate.h"

namespace {

/* A match with the option's own limit and a 30 Hz simulation: the shape most of the cases use. */
PictureRateLimit in_match( int optionFps )
{
        PictureRateLimit limit;
        limit.noCap = false;
        limit.headless = false;
        limit.turbo = false;
        limit.fastPass = false;
        limit.inGame = true;
        limit.inShell = false;
        limit.optionFps = optionFps;
        limit.logicFps = 30;
        limit.shellCap = 60;
        return limit;
}

PictureRateLimit in_shell( int optionFps )
{
        PictureRateLimit limit = in_match( optionFps );
        limit.inShell = true;
        return limit;
}

PictureRateLimit at_the_loading_screen( int optionFps )
{
        /* Not in a game and not in the shell either: a loading screen, a mission's briefing. */
        PictureRateLimit limit = in_match( optionFps );
        limit.inGame = false;
        return limit;
}

}  // namespace

TEST(picture_rate_uses_the_players_limit_in_a_match)
{
        CHECK_EQ( Picture_Rate_For( in_match( 240 ) ), 240 );
        CHECK_EQ( Picture_Rate_For( in_match( 180 ) ), 180 );
        CHECK_EQ( Picture_Rate_For( in_match( 165 ) ), 165 );
        CHECK_EQ( Picture_Rate_For( in_match( 144 ) ), 144 );
        CHECK_EQ( Picture_Rate_For( in_match( 120 ) ), 120 );
        CHECK_EQ( Picture_Rate_For( in_match( 60 ) ), 60 );
        /* The phone's fastest box is 60 and its slowest is 30; 30 is a deliberate choice, not a floor. */
        CHECK_EQ( Picture_Rate_For( in_match( 30 ) ), 30 );
}

TEST(picture_rate_off_is_uncapped_in_a_match)
{
        CHECK_EQ( Picture_Rate_For( in_match( 0 ) ), 0 );
}

TEST(picture_rate_off_still_caps_the_shell_and_every_non_match_screen)
{
        /* GitHub #153: the main menu draws next to nothing and ran a card hottest with no cap. */
        CHECK_EQ( Picture_Rate_For( in_shell( 0 ) ), 60 );
        CHECK_EQ( Picture_Rate_For( at_the_loading_screen( 0 ) ), 60 );
        /* And a chosen limit is the shell's rate too. */
        CHECK_EQ( Picture_Rate_For( in_shell( 30 ) ), 30 );
        CHECK_EQ( Picture_Rate_For( at_the_loading_screen( 144 ) ), 144 );
}

TEST(picture_rate_never_goes_under_the_logics_own_rate)
{
        /* A 60 Hz simulation with a 30 picture limit still needs a picture per tick. */
        PictureRateLimit fast = in_match( 30 );
        fast.logicFps = 60;
        CHECK_EQ( Picture_Rate_For( fast ), 60 );

        /* The same floor holds in the shell, where Off's 60 is already at the rate. */
        PictureRateLimit shell = in_shell( 0 );
        shell.logicFps = 60;
        CHECK_EQ( Picture_Rate_For( shell ), 60 );

        /* A limit above the logic's rate is left alone, not pulled down to it. */
        PictureRateLimit slow = in_match( 240 );
        slow.logicFps = 30;
        CHECK_EQ( Picture_Rate_For( slow ), 240 );
}

TEST(picture_rate_uncapped_switches_beat_every_limit)
{
        /* -noFPSLimit is the benchmark switch: every pass the machine can make, in a match, in the
           menu and on a loading screen alike - the GLES device used to cap it at 60. */
        PictureRateLimit noCap = in_match( 60 );
        noCap.noCap = true;
        CHECK_EQ( Picture_Rate_For( noCap ), 0 );

        PictureRateLimit noCapShell = in_shell( 0 );
        noCapShell.noCap = true;
        CHECK_EQ( Picture_Rate_For( noCapShell ), 0 );

        PictureRateLimit headless = in_match( 60 );
        headless.headless = true;
        CHECK_EQ( Picture_Rate_For( headless ), 0 );

        PictureRateLimit turbo = in_match( 60 );
        turbo.turbo = true;
        CHECK_EQ( Picture_Rate_For( turbo ), 0 );

        /* -video and a replay's fast-forward run a logic frame a pass; a picture cap would hold the
           recording's frames. */
        PictureRateLimit fast = in_match( 60 );
        fast.fastPass = true;
        CHECK_EQ( Picture_Rate_For( fast ), 0 );
}

TEST(picture_rate_of_a_phone_is_one_of_its_two_boxes)
{
        /* The phone's Options.ini can only hold 60 or 30 (forcePhoneOptions), so 60 and 30 are the
           only rates a phone presents at with a match running; Off is unreachable there. */
        CHECK_EQ( Picture_Rate_For( in_match( 60 ) ), 60 );
        CHECK_EQ( Picture_Rate_For( in_match( 30 ) ), 30 );
        CHECK( Picture_Rate_For( in_match( 60 ) ) > Picture_Rate_For( in_match( 30 ) ) );
}

TEST(picture_rate_is_independent_of_the_order_the_inputs_were_set)
{
        /* The rule is a function of the values, not of the struct's padding: two copies with every
           field written the same way answer the same, which is what lets GameEngine and a test build
           it from different sources. */
        PictureRateLimit a = in_match( 144 );
        PictureRateLimit b = in_match( 0 );
        b.optionFps = 144;
        CHECK_EQ( Picture_Rate_For( a ), Picture_Rate_For( b ) );
}
