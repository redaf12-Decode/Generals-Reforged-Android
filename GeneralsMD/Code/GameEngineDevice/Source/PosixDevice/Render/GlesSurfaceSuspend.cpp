// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// SdlGpuFrame.cpp's Android surface handshake, which a GLES build does not compile.  The GLES context
// owns its EGL surface and lets go of it with the window, so SdlGameEngine's background and foreground
// calls have nothing to do here.

void SdlGpuFrame_SetWindowSuspended(bool suspended)
{
        (void)suspended;
}
