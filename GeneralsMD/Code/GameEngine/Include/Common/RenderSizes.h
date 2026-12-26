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

#pragma once

// RenderSizes.h
//
// The sizes the game draws its own frame at, where the frame is a back buffer the presenter puts on
// the screen (SdlPresentFit.h): a phone, whose display reports one size and whose frame can therefore
// be any size at all, and a desktop window, which can be resized to anything.
//
// One list, read by both halves of the app.  The launcher's render-size row offers exactly these, as
// -xres/-yres (android/app/src/main/java/com/ports/zerohourreforged/DisplayResolution.java), and the
// game offers them back: the options menu's resolution list (Monitors.h - SdlDisplays.cpp's phone
// branch) and the adapter's mode list (PosixDirect3D9).  A size on one side alone is a choice the
// other cannot show - the menu then lists the panel's size under a game drawn at another, and
// accepting any option there throws the launcher's size away - which is why
// Tests/run_render_sizes_test.sh compares this table with the launcher's.
//
// Every size is at least the floor the .wnd layouts were drawn at (MIN_DISPLAY_MODE_WIDTH/HEIGHT,
// Monitors.h).  Under it the layouts shrink while the lettering does not - GlobalLanguage's
// adjustFontSizeForScreen keeps a font at its designed size - so 640x480 is not on the list.
//
// Smallest first, and by area within one long side: the order the launcher draws them in.

#include "Common/Monitors.h"

enum
{
        RENDER_SIZE_COUNT = 16,
};

/** Every size the game renders to, smallest first: RENDER_SIZE_COUNT entries. */
inline const DisplayModeEntry *renderSizes( void )
{
        static const DisplayModeEntry sizes[ RENDER_SIZE_COUNT ] =
        {
                {  800,  600 },         // SVGA, and the size the layouts were drawn at
                { 1024,  768 },         // XGA
                { 1152,  864 },         // XGA+
                { 1280,  720 },         // HD
                { 1280,  800 },         // WXGA
                { 1280,  960 },         // SXGA-
                { 1280, 1024 },         // SXGA
                { 1366,  768 },         // FWXGA
                { 1440,  900 },         // WXGA+
                { 1600,  900 },         // HD+
                { 1600, 1200 },         // UXGA
                { 1680, 1050 },         // WSXGA+
                { 1920, 1080 },         // Full HD
                { 1920, 1200 },         // WUXGA
                { 2560, 1440 },         // QHD
                { 3840, 2160 },         // 4K UHD
        };
        return sizes;
}

/** True for a size on the list: the game draws it as asked rather than applying its own caps. */
inline bool isRenderSize( int width, int height )
{
        const DisplayModeEntry *sizes = renderSizes();
        for( int index = 0; index < RENDER_SIZE_COUNT; ++index )
        {
                if( sizes[ index ].width == width && sizes[ index ].height == height )
                        return true;
        }
        return false;
}
