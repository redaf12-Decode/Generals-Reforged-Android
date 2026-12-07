#!/usr/bin/env bash
# Source and pure-logic checks for the GLES surface setup: EGL format, orientation, rotation and
# Present.  The pure geometry test needs no SDL, EGL or device.  The source checks pin the ordering
# and failure handling that cannot be exercised without an Android surface.
#
# This script is intentionally not wired into the engine's main test run: a device or emulator is
# still required for the end-to-end picture.  Run it from a host checkout:
#   bash GeneralsMD/Code/Tests/run_gles_surface_test.sh
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
SDL_ENGINE="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlGameEngine.cpp"
CONTEXT="$RENDER/GlesContext.cpp"
CONTEXT_HEADER="$RENDER/GlesContext.h"
DEVICE="$RENDER/GlesDevice9.cpp"
DEVICE_HEADER="$RENDER/GlesDevice9.h"
API="$RENDER/GlesApi.cpp"
API_REQUIREMENTS="$RENDER/GlesApiRequirements.h"
RESOURCES="$RENDER/GlesResources.cpp"
TEXTURE="$RENDER/GlesTexture.cpp"

fail()
{
        echo "FAIL $1"
        exit 1
}

ok()
{
        echo "OK $1"
}

# The pure rules: four orientations, the top-left -> bottom-left rotation, and no width/height guess.
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -I"$RENDER" \
        "$HERE/gles_surface_test.cpp" -o /tmp/gles_surface_selfcheck.$$ || fail "the surface test does not compile"
/tmp/gles_surface_selfcheck.$$ || fail "the surface rules failed"
rm -f /tmp/gles_surface_selfcheck.$$
ok "the four orientations and the rotated viewport/scissor rules"

python3 - "$CONTEXT" "$CONTEXT_HEADER" "$DEVICE" "$DEVICE_HEADER" "$API" "$API_REQUIREMENTS" "$SDL_ENGINE" "$RESOURCES" "$TEXTURE" <<'PY' || exit 1
import sys

context, context_header, device, device_header, api, api_requirements, sdl_engine, resources, texture = (
        open(path, encoding="utf-8").read() for path in sys.argv[1:])

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(1)

def forbid(text, needle, what):
    if needle in text:
        print("FAIL %s: found %s" % (what, needle))
        sys.exit(1)

for name in ("SDL_GL_RED_SIZE", "SDL_GL_GREEN_SIZE", "SDL_GL_BLUE_SIZE", "SDL_GL_ALPHA_SIZE"):
    require(context, name, "the RGBA8888 request")
    require(context, "get_attribute(%s" % name, "the actual EGL/GL readback")
require(context, "SDL_GL_DEPTH_SIZE, 24", "the depth request")
require(context, "SDL_GL_STENCIL_SIZE, 8", "the stencil request")
require(context, "SDL_GL_GetAttribute", "reading the chosen EGLConfig")
require(context_header, "DefaultFramebufferRGBA8", "the actual-format verdict")
require(context, "FramebufferFormatString", "the actual-format diagnostic")
require(context, "s_window_attributes_prepared", "the before-window ordering guard")
require(context, "SDL_GL_CreateContext", "the SDL-owned context")
require(context, "eglQuerySurface", "the actual EGL drawable is queried")
require(context, "GL_VIEWPORT", "the GL drawable is cross-checked at context creation")
require(api_requirements, "X(BlitFramebuffer, \"glBlitFramebuffer\")",
        "glBlitFramebuffer is a required GLES 3.1 entry point")
require(api, "GLES_API_REQUIRED_FUNCTIONS", "the loader expands the required entry-point list")
require(device, "Gl.Api().BlitFramebuffer == NULL", "Present rejects an unloaded blit")
require(device, "presentTarget != 0 && SurfaceRotation != 0",
        "Present has a rotated offscreen composition path")
require(device, "Present_Rotated(BackTargetColour", "the rotated FBO is composed from its colour texture")
require(device, "Gles_Map_Rect_To_Target", "viewport/scissor use one logical-to-GL transform")
require(device, "Gles_Surface_Rotation", "surface rotation is logical-vs-drawable, not display delta")
forbid(device, "Viewport_With_Rotation", "the viewport is not set twice with different transforms")
forbid(device, "Scissor_With_Rotation", "the scissor is not rotated by a second path")
require(device, "SDL_GetWindowSize(window", "the window's point size")
require(device, "SDL_GetWindowSizeInPixels(window", "the drawable's pixel size")
require(device_header, "unsigned WindowWidth", "separate window and drawable fields")
require(device_header, "unsigned SdlDrawableWidth", "SDL pixel size is diagnostic-only")
require(device_header, "unsigned SurfaceGeneration", "surface recreation has a generation")
require(device, "Gl.DefaultFramebufferRGBA8()", "the internal target keeps RGBA8 when EGL is not")
require(device, "SDL_GetDisplayForWindow", "the window's own display")
require(device, "SDL_GetNaturalDisplayOrientation", "the natural display orientation")
require(device, "SDL_GetCurrentDisplayOrientation", "the current display orientation")
require(device, "Gles_Rotation_From_Orientation_Degrees", "the four-orientation delta")
require(device, "Gles_Rotate_Rect", "the shared viewport/scissor transform")
require(device, "Drawable_Rotated(drawableWidth, drawableHeight)", "the rotated target canvas")
require(device, "SurfaceRotationApplies = false", "render targets are not surface-rotated")
require(device, "srcLeft = std::max(0, std::min(srcLeft", "the present source is clamped")
require(device, "dstLeft = std::max(0, std::min(dstLeft", "the present destination is clamped")
require(device, "Gles_Target_Storage_Of(backFormat", "the back target chooses storage from the logical back-buffer format")
require(device, "backFormat == D3DFMT_A8R8G8B8 || backFormat == D3DFMT_X8R8G8B8",
        "only an 8888 logical back buffer may take the direct default-framebuffer path")
require(device, "Parameters.BackBufferWidth", "the back target is sized by the D3D9 back buffer, not the last render target")
require(device, "Gles_Present_Destination", "the present source/destination rectangles have one pure rule")
require(device, "Gles_Rotation_Uv_Rect(SurfaceRotation", "a cropped rotated present keeps its source rectangle")
require(device, "dest == BackBuffer", "StretchRect can target the back buffer without making a texture copy")
require(device, "FrameBackTarget = drawFramebuffer", "a back-buffer StretchRect records the target Present will use")
require(device, "the EGL drawable has no positive size", "a missing drawable is a named refusal, not a silent fallback")
require(device, "Gl.DepthBits() != requiredDepth", "the direct path requires the exact depth precision")
require(device, "Present refused a source/destination rectangle", "a direct present refuses rectangles it cannot honour")
require(device, "customDepth = depth != NULL && depth != DepthSurface",
        "a custom DepthStencil still forces the offscreen target")
require(device, "BackTargetGeneration", "a recreated surface rebuilds the back target")
require(device, "FrameBackTarget = 0", "a reset retires the recorded frame target")
require(device, "Resources->Upload_Target", "a GPU UpdateSurface pushes its region back into the target texture")
require(device, "UpdateSurface refused the back buffer", "an unsupported back-buffer UpdateSurface is named")
require(device, "StretchRect refused the back buffer after the GPU blit failed",
        "a failed back-buffer blit never falls back to a CPU copy Present cannot see")
require(resources, "GlesResources::Upload_Target", "the target sub-image upload is a resource operation")
require(resources, "Api.TexSubImage2D", "the target upload uses a sub-image store, not a reallocation")
require(resources, "Gles_Target_Storage_Of(first.format()", "render targets choose shader RGBA storage")
require(resources, "Target_Size_Allowed(width, height", "targets check the context size limits")
require(device, "MaxRenderbufferExtent", "device caps expose the validated renderbuffer limit")
require(device, "CreateRenderTarget", "the device checks target creation limits")
require(texture, "Gles_Target_Storage_Of", "the target storage rule is a texture-layer function")
require(resources, "Depths.find", "depth resources are looked up by surface identity")
require(resources, "Gles_Depth_Key_Of(depthSurface, width, height)",
        "the depth key is the surface plus the target size it is attached to")
require(resources, "depth_storage_format(key.Format, internalFormat, key.Stencil, ignored)",
        "the depth key carries the format and the stencil flag")
require(resources, "own size is not part of the storage decision",
        "the surface's own image size is reported, not enforced")
require(device, "Gles_Depth_Key_Of(depth, backWidth, backHeight)",
        "the back-buffer depth is keyed by the logical back-buffer size")
require(device, "Gles_Rotation_Uv_Rect(SurfaceRotation", "the rotated present uses the one UV rule for its source rectangle")
require(device_header, "int NaturalOrientationDegrees", "the natural orientation is kept for the log")
require(device, "rotation_source=%s", "the surface log names what decided the rotation")
require(resources, "entry.References > 1", "shared depth resources are reference counted")
require(resources, "Depth_Renderbuffer", "the depth registry owns the shared renderbuffer")
require(resources, "Release_Depth", "targets release, rather than delete, shared depth")
require(resources, "OwnerAlive", "a destroyed depth surface cannot be reused")
forbid(resources.split("GLuint GlesResources::Framebuffer", 1)[1].split("void GlesResources::Forget_Targets_With_Depth", 1)[0],
       "GenRenderbuffers", "Framebuffer must not create a private renderbuffer per color target")
require(device, "const bool customDepth = depth != NULL && depth != DepthSurface",
        "a custom DepthStencil is distinguished from the back-buffer depth")
require(device, "Back_Target(&backRefusal, depth, customDepth)",
        "the back-buffer path passes the selected depth surface")
require(device, "Resources->Depth_Renderbuffer(depth", "the back-buffer target uses the shared depth registry")
require(device, "Resources->Release_Depth(BackTargetDepthKey)",
        "the back-buffer target releases its shared depth reference")
forbid(device, "DeleteRenderbuffers(1, &BackTargetDepth)", "the device must not delete a shared depth renderbuffer")
forbid(device, "Forget_Targets_With_Depth(BackTargetDepth)",
       "releasing the back target must not destroy other color targets using the same depth")
forbid(device.split("Update_Surface_Dimensions", 1)[1].split("void GlesDevice9::Drawable_Rotated", 1)[0],
       "SDL_GetPrimaryDisplay", "rotation must use the window's display, not the primary display")
forbid(device.split("RenderResult GlesDevice9::Present", 1)[1].split("RenderResult GlesDevice9::Reset", 1)[0],
       "Finish()", "Present must not add glFinish")

# The attributes must be requested before each window exists, on both the desktop and Android paths.
for create in ("SDL_CreateWindow( \"Command and Conquer Generals Zero Hour\", width, height, flags )",
               "SDL_CreateWindow( \"Command and Conquer Generals Zero Hour\", bounds.w, bounds.h, flags )"):
    index = sdl_engine.find(create)
    if index < 0:
        print("FAIL cannot find window creation: %s" % create)
        sys.exit(1)
    prepare = sdl_engine.rfind("Graphics_Backend_Prepare_Window()", 0, index)
    if prepare < 0:
        print("FAIL window created before Graphics_Backend_Prepare_Window")
        sys.exit(1)
    init = sdl_engine.rfind("SDL_Init", 0, prepare)
    if init < 0:
        print("FAIL attributes set before SDL_Init; SDL_GL_SetAttribute is a no-op there")
        sys.exit(1)
    if sdl_engine.find("SDL_CreateWindow", prepare, index) >= 0:
        print("FAIL another window is created between attributes and this window")
        sys.exit(1)

print("OK the source pins the EGL format, display orientation, rotation and Present guards")
PY

ok "GLES surface source checks"
