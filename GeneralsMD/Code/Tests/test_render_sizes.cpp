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
/*
 * Common/RenderSizes.h - the sizes the game renders to, checked without a device.
 *
 * The list is read by three places that must agree: the launcher's render-size row, the options
 * menu's resolution list and the adapter's mode list.  run_render_sizes_test.sh compares it with
 * the launcher's Java; what is checked here is the table itself - that it is one run of sizes from
 * the layouts' own floor upwards, smallest first, with no size twice, so the menu's dropdown and a
 * -xres/-yres pair cannot mean two different things.
 */
#include "test_harness.h"
#include "Common/RenderSizes.h"

namespace
{
        /* The launcher's list, in its own order; the runner below checks that Java still says this. */
        const int EXPECTED[][2] =
        {
                {  800,  600 }, { 1024,  768 }, { 1152,  864 }, { 1280,  720 },
                { 1280,  800 }, { 1280,  960 }, { 1280, 1024 }, { 1366,  768 },
                { 1440,  900 }, { 1600,  900 }, { 1600, 1200 }, { 1680, 1050 },
                { 1920, 1080 }, { 1920, 1200 }, { 2560, 1440 }, { 3840, 2160 },
        };
        const int EXPECTED_COUNT = sizeof( EXPECTED ) / sizeof( EXPECTED[0] );
}

TEST(the_render_sizes_are_the_launcher_list)
{
        CHECK_EQ( RENDER_SIZE_COUNT, EXPECTED_COUNT );
        const DisplayModeEntry *sizes = renderSizes();
        for( int index = 0; index < EXPECTED_COUNT; ++index )
        {
                CHECK_EQ( sizes[ index ].width, EXPECTED[ index ][ 0 ] );
                CHECK_EQ( sizes[ index ].height, EXPECTED[ index ][ 1 ] );
        }
}

TEST(every_render_size_is_at_least_the_layout_floor)
{
        /* Under the floor the .wnd layouts scale down while GlobalLanguage keeps the lettering at its
                 designed size, so the text runs out of its boxes: 640x480 is why the launcher no longer
                 offers one. */
        const DisplayModeEntry *sizes = renderSizes();
        for( int index = 0; index < RENDER_SIZE_COUNT; ++index )
        {
                CHECK( sizes[ index ].width >= MIN_DISPLAY_MODE_WIDTH );
                CHECK( sizes[ index ].height >= MIN_DISPLAY_MODE_HEIGHT );
        }
}

TEST(the_render_sizes_are_smallest_first_and_none_twice)
{
        const DisplayModeEntry *sizes = renderSizes();
        for( int index = 1; index < RENDER_SIZE_COUNT; ++index )
        {
                const DisplayModeEntry &previous = sizes[ index - 1 ];
                const DisplayModeEntry &current = sizes[ index ];
                const int previousSide = previous.width > previous.height ? previous.width : previous.height;
                const int currentSide = current.width > current.height ? current.width : current.height;
                CHECK( previousSide < currentSide
                                || ( previousSide == currentSide
                                        && previous.width * previous.height < current.width * current.height ) );
        }
}

TEST(is_render_size_answers_the_list_and_nothing_else)
{
        const DisplayModeEntry *sizes = renderSizes();
        for( int index = 0; index < RENDER_SIZE_COUNT; ++index )
        {
                CHECK( isRenderSize( sizes[ index ].width, sizes[ index ].height ) );
        }

        // A panel's own size, the size the game was drawn at, a size off the list, and nothing at all.
        CHECK( !isRenderSize( 1080, 2400 ) );
        CHECK( !isRenderSize( 640, 480 ) );
        CHECK( !isRenderSize( 1024, 600 ) );
        CHECK( !isRenderSize( 0, 0 ) );
}
