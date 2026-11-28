// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GLES adapter.  See GlesDirect3D9.h.

#include "GlesDirect3D9.h"

#include "PosixDevice9.h"
#include "GlesDevice9.h"

#include <stdio.h>

namespace {

class GlesDirect3D9 : public PosixDirect3D9
{
public:
        RenderResult CreateDevice(unsigned int adapter, D3DDEVTYPE type, RenderWindow focus_window,
                RenderUInt32 behaviour_flags, D3DPRESENT_PARAMETERS *parameters, IDirect3DDevice9 **device) override
        {
                if (device == NULL) {
                        return D3DERR_INVALIDCALL;
                }
                *device = NULL;
                if (adapter != 0 || type != D3DDEVTYPE_HAL || parameters == NULL) {
                        return D3DERR_INVALIDCALL;
                }
                RenderWindow window = parameters->hDeviceWindow != NULL ? parameters->hDeviceWindow : focus_window;
                if (window == NULL) {
                        fprintf(stderr, "GlesDirect3D9: the GLES backend needs a window; there is none\n");
                        return D3DERR_NOTAVAILABLE;
                }
                if (parameters->BackBufferWidth == 0 || parameters->BackBufferHeight == 0) {
                        fprintf(stderr, "GlesDirect3D9: a back buffer of %u x %u; this device needs its size given\n",
                                parameters->BackBufferWidth, parameters->BackBufferHeight);
                        return D3DERR_INVALIDCALL;
                }
                GlesDevice9 *created = new GlesDevice9(this, window, *parameters);
                RenderResult result = created->Gles_Create_Frame();
                if (Render_Succeeded(result)) {
                        result = created->Create_Implicit_Surfaces();
                }
                if (Render_Failed(result)) {
                        created->Release();
                        return result;
                }
                *device = created;
                return D3D_OK;
        }
};

} // namespace

IDirect3D9 *Gles_Create_Direct3D9()
{
        return new GlesDirect3D9();
}
