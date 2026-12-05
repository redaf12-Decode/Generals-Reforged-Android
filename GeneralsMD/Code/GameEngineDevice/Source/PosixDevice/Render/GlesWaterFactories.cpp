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
** Hazard clouds and shared-volume water are SDL_GPU features.  The native GLES build keeps the
** engine's CPU/classic paths by answering the backend-neutral factories with "unsupported".
** ModernWater::Supported and WaterScreenReflection::Supported stay in W3DWater.cpp, which already
** answers them from PosixWaterGpuAvailable.
*/

#include "Platform/HazardCloud.h"
#include "Platform/HazardCloudShared.h"

namespace HazardCloud {

bool Supported()
{
    return false;
}

std::unique_ptr<Layer> CreateLayer()
{
    return nullptr;
}

void ReleaseDevice()
{
}

}

namespace HazardCloudShared {

bool Supported()
{
    return false;
}

std::unique_ptr<Renderer> CreateRenderer()
{
    return nullptr;
}

}
