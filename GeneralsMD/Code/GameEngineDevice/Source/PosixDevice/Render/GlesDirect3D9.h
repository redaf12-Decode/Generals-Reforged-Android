// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The GLES adapter: the IDirect3D9 Direct3DCreate9 hands back when the GLES backend is selected.
**
** It is PosixDirect3D9 with one difference: CreateDevice makes a GlesDevice9 and gives it an SDL OpenGL
** ES context instead of an SDL_GPU device.  The caps, the modes, the Check* answers and the identifier
** are the same code the Vulkan adapter uses, because they describe the same Direct3D 9 contract.
*/

#pragma once

#ifndef GLESDIRECT3D9_H
#define GLESDIRECT3D9_H

struct IDirect3D9;

/// The adapter for the GLES backend.  The caller owns the reference D3D9 gives it.
IDirect3D9 *Gles_Create_Direct3D9();

#endif // GLESDIRECT3D9_H
