/*
**      Copyright 2026 İlyas Akın
**      Additional terms under GNU GPL section 7 apply: see LICENSE.md.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Added 2026 for the Android port; see NOTICE.md and the git history.
/*
 * GameClient/View.h - the camera's two zoom limits, checked without a match.
 *
 * The numbers are the retail ones: DefaultGameData.ini's MaxCameraHeight 310 and MinCameraHeight 100,
 * so the wheel's own ceiling is 310 * 2.9 = 899 and its own floor 100 * 1.25 = 125, and a map opens
 * framed at 310.  The launcher's -cameraZoomOut and -cameraZoomIn are percentages of those, and three
 * things have to hold whatever it sends: 100% is exactly what the game did before the switches
 * existed, a cap can never pull the camera inside the framing the map opens at, and a larger zoom-in
 * number means closer rather than further.
 */
#include "test_harness.h"
#include "GameClient/View.h"

namespace
{
        const Real MAP_FRAMING = 310.0f;
        const Real WHEEL_CEILING = MAP_FRAMING * VIEW_ZOOM_OUT_LIMIT_FACTOR;
        const Real MIN_CAMERA_HEIGHT = 100.0f;
        /* The closest the launcher's zoom-in row offers (CameraLimits.ZOOM_IN_MIN); the runner below
           checks that the Java and this number still agree. */
        const Real LAUNCHER_ZOOM_IN_MIN = 50.0f;

        /* What View::getZoomOutLimit() works out for a match on a map framed at MAP_FRAMING. */
        Real wheel_ceiling( Real percent )
        {
                return View_zoomCeilingFor( WHEEL_CEILING, MAP_FRAMING, percent );
        }

        /* What View::getTouchZoomOutLimit() works out for the same match. */
        Real pinch_ceiling( Real percent )
        {
                return View_zoomCeilingFor( MAP_FRAMING, MAP_FRAMING, percent );
        }

        Real closest( Real percent )
        {
                return View_zoomInLimitFor( MIN_CAMERA_HEIGHT, percent );
        }
}

TEST( camera_absent_switches_keep_the_games_own_limits )
{
        CHECK_NEAR( wheel_ceiling( 0.0f ), 899.0f, 0.01f );
        CHECK_NEAR( pinch_ceiling( 0.0f ), 310.0f, 0.01f );
        CHECK_NEAR( closest( 0.0f ), 125.0f, 0.01f );
}

TEST( camera_a_hundred_percent_is_the_games_own_limits )
{
        CHECK_NEAR( wheel_ceiling( 100.0f ), 899.0f, 0.01f );
        CHECK_NEAR( pinch_ceiling( 100.0f ), 310.0f, 0.01f );
        CHECK_NEAR( closest( 100.0f ), 125.0f, 0.01f );
}

TEST( camera_zoom_out_scales_the_wheel_ceiling )
{
        CHECK_NEAR( wheel_ceiling( 150.0f ), 1348.5f, 0.01f );
        CHECK_NEAR( wheel_ceiling( 300.0f ), 2697.0f, 0.01f );
        CHECK( wheel_ceiling( 300.0f ) > wheel_ceiling( 150.0f ) );
}

TEST( camera_zoom_out_scales_the_pinch_from_the_maps_own_height )
{
        /* The pinch reached the map's height before the launcher could move it, so 100% is 310 and not
           the wheel's 899.  Anything else would silently widen the phone's reach in a default install. */
        CHECK_NEAR( pinch_ceiling( 125.0f ), 387.5f, 0.01f );
        CHECK_NEAR( pinch_ceiling( 200.0f ), 620.0f, 0.01f );
        CHECK_NEAR( pinch_ceiling( 300.0f ), 930.0f, 0.01f );
}

TEST( camera_a_zoom_out_cap_cannot_cut_into_the_maps_framing )
{
        /* 25% of 899 is 224.75, under the height the map opens at: the cap stops at the framing, because
           a tighter cap would throw away the view the map's author built. */
        CHECK_NEAR( wheel_ceiling( 25.0f ), MAP_FRAMING, 0.01f );
        CHECK_NEAR( pinch_ceiling( 25.0f ), MAP_FRAMING, 0.01f );
        CHECK_NEAR( wheel_ceiling( 34.0f ), MAP_FRAMING, 1.0f );
}

TEST( camera_zoom_in_is_a_divisor_so_a_bigger_number_is_closer )
{
        CHECK_NEAR( closest( 200.0f ), 62.5f, 0.01f );
        CHECK_NEAR( closest( 300.0f ), 125.0f * 100.0f / 300.0f, 0.01f );
        CHECK_NEAR( closest( 50.0f ), 250.0f, 0.01f );
        CHECK( closest( 200.0f ) < closest( 50.0f ) );
}

TEST( camera_every_limit_is_ordered )
{
        /* Outwards: the ceiling is never under the framing, whatever percentage was sent - a cap that
           crossed it would throw away the view the map opens at.  Inwards: the closest point stays
           positive.  A zoom-in cap low enough to reach the map's framing is not the rule's business:
           View::init notices it and falls back to the game's own floor. */
        const Real percents[] = { 0.0f, 25.0f, 50.0f, 100.0f, 125.0f, 200.0f, 300.0f, 400.0f };
        for ( int i = 0; i < (int)( sizeof( percents ) / sizeof( percents[0] ) ); ++i )
        {
                const Real percent = percents[i];
                CHECK( wheel_ceiling( percent ) >= MAP_FRAMING );
                CHECK( pinch_ceiling( percent ) >= MAP_FRAMING );
                CHECK( closest( percent ) > 0.0f );
        }
        /* The launcher's own ladder, in both directions, keeps the closest point under the framing. */
        CHECK( closest( LAUNCHER_ZOOM_IN_MIN ) < MAP_FRAMING );
}
