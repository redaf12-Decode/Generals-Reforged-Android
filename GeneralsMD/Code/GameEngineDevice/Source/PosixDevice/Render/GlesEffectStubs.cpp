/*
**     Copyright 2026 İlyas Akın
**     Additional terms under GNU GPL section 7 apply: see LICENSE.md.
**
**     This program is free software: you can redistribute it and/or modify
**     it under the terms of the GNU General Public License as published by
**     the Free Software Foundation, either version 3 of the License, or
**     (at your option) any later version.
**
**     This program is distributed in the hope that it will be useful,
**     but WITHOUT ANY WARRANTY; without even the implied warranty of
**     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**     GNU General Public License for more details.
**
**     You should have received a copy of the GNU General Public License
**     along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

/*
** The native GLES backend does not carry the SDL_GPU post, sun-shadow or capture implementations.
** The engine still links against their small, backend-neutral entry points, so this file answers
** them with the documented "not available" result.  A false answer makes the engine keep its CPU
** or classic path; it never draws with a half-initialised GPU object.
*/

#include "PosixDevice9.h"

#include "Platform/RenderEffects.h"
#include "Platform/RenderParticles.h"
#include "Platform/RenderPost.h"
#include "Platform/RenderTeamGlow.h"
#include "Platform/RendererBackend.h"
#include "Platform/RendererName.h"
#include "Platform/RenderWaterFoam.h"
#include "Platform/SunShadow.h"
#include "W3DDevice/GameClient/W3DReachOverlay.h"

#include <string>
#include <vector>

struct SdlMainViewSnapshot;
struct SdlGpuParticlesContext;
enum class SdlSceneCapturePhase;

bool PosixDevice9::Commit_Terrain_Lighting()
{
    return false;
}

namespace SunShadow {

bool Begin(IDirect3DDevice9 *, unsigned)
{
    return false;
}

bool End(IDirect3DDevice9 *)
{
    return false;
}

void Clear(IDirect3DDevice9 *)
{
}

bool FillSmoke(IDirect3DDevice9 *, const float *, unsigned, float)
{
    return false;
}

bool CasterEffects(IDirect3DDevice9 *)
{
    return false;
}

void SetCasterEffect(IDirect3DDevice9 *, unsigned, const float[4])
{
}

CasterEffect GetCasterEffect(IDirect3DDevice9 *)
{
    return CasterEffect();
}

void SetSmokeGlow(IDirect3DDevice9 *, bool)
{
}

bool Parameters(IDirect3DDevice9 *, float, float, float, float, float, float, float)
{
    return false;
}

bool ReceivesView(IDirect3DDevice9 *)
{
    return false;
}

bool OwnsSceneShadows(IDirect3DDevice9 *)
{
    return false;
}

bool EnterScene(IDirect3DDevice9 *, bool)
{
    return false;
}

void LeaveScene(IDirect3DDevice9 *, bool)
{
}

void ExcludeReceivers(IDirect3DDevice9 *, bool)
{
}

bool ReceiversExcluded(IDirect3DDevice9 *)
{
    return false;
}

std::string Report(IDirect3DDevice9 *)
{
    return "sun shadow unavailable (native OpenGL ES)";
}

}

namespace RenderParticles {

void AllowEnhancements(IDirect3DDevice9 *, bool)
{
}

void SetSoftParticles(IDirect3DDevice9 *, bool)
{
}

void SetCardLook(IDirect3DDevice9 *, CardLook)
{
}

void TakeSceneDepth(IDirect3DDevice9 *)
{
}

}

namespace RenderEffects {

void AllowDrawEffects(IDirect3DDevice9 *, bool)
{
}

bool DrawEffectsAvailable(IDirect3DDevice9 *)
{
    return false;
}

bool TakesDrawEffect(IDirect3DDevice9 *, unsigned)
{
    return false;
}

void SetDrawEffect(IDirect3DDevice9 *, unsigned, const float[4])
{
}

unsigned RequestedDrawEffect(IDirect3DDevice9 *, float parameters[4])
{
    if (parameters != nullptr) {
        for (unsigned index = 0; index < 4; ++index) {
            parameters[index] = 0.0f;
        }
    }
    return 0;
}

bool WorldEffectsAvailable(IDirect3DDevice9 *)
{
    return false;
}

}

namespace RenderTeamGlow {

void SetDraw(IDirect3DDevice9 *, bool)
{
}

bool Available(IDirect3DDevice9 *)
{
    return false;
}

}

namespace RenderWaterFoam {

bool Available(IDirect3DDevice9 *)
{
    return false;
}

bool Ready(IDirect3DDevice9 *)
{
    return false;
}

}

namespace RenderPost {

bool EnvironmentAvailable(IDirect3DDevice9 *)
{
    return false;
}

void SetEnvironment(IDirect3DDevice9 *, const Environment &)
{
}

bool DistortionAvailable(IDirect3DDevice9 *)
{
    return false;
}

void SetWarps(IDirect3DDevice9 *, const Warp *, unsigned)
{
}

void SetHeatSplats(IDirect3DDevice9 *, const float *, unsigned)
{
}

void BeginMain(IDirect3DDevice9 *, const Settings &)
{
}

unsigned BeginView(IDirect3DDevice9 *, bool, float, float, bool)
{
    return 0;
}

void EndView(IDirect3DDevice9 *, unsigned)
{
}

void OpaqueScene(IDirect3DDevice9 *, bool)
{
}

void BeforeTransparent(IDirect3DDevice9 *)
{
}

void FinishScene(IDirect3DDevice9 *, bool)
{
}

bool ReplacesLegacyBloom(IDirect3DDevice9 *)
{
    return false;
}

void SetSceneStandIn(IDirect3DDevice9 *, IDirect3DBaseTexture9 *, IDirect3DSurface9 *)
{
}

void SetGlowDraw(IDirect3DDevice9 *, bool)
{
}

void Sky(IDirect3DDevice9 *)
{
}

}

bool PosixRenderer_Main_View(IDirect3DDevice9 *, SdlMainViewSnapshot &)
{
    return false;
}

bool PosixRenderer_Capture_Main_View(IDirect3DDevice9 *, SdlSceneCapturePhase, SdlMainViewSnapshot &)
{
    return false;
}

bool PosixGpuParticles_Context(IDirect3DDevice9 *, SdlGpuParticlesContext &)
{
    return false;
}

Bool SdlReachOverlay_Draw(CameraClass &, const std::vector<const ReachOverlayField *> &)
{
    return FALSE;
}

Bool SdlReachOverlay_Release()
{
    return FALSE;
}

const char16_t *PosixRenderer_Name(void)
{
    return u"OpenGL ES";
}

RendererBackend PosixRenderer_Backend(void)
{
    return RENDERER_BACKEND_GLES;
}
