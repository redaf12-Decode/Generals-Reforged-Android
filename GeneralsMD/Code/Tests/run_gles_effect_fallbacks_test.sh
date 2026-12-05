#!/usr/bin/env bash
# Host audit of the GLES effect boundary.
#
# The GLES backend deliberately answers the SDL_GPU-only effect entry points with "not available".
# That is only safe if the answer is consistently false and the engine's classic/CPU fallback is
# present.  These are source assertions because the effect front ends pull in engine types; the
# behavioural GLES paths themselves are covered by the other host suites.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
W3D="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient"

python3 - "$RENDER" "$W3D" <<'PY'
import re
import sys
from pathlib import Path

render = Path(sys.argv[1])
w3d = Path(sys.argv[2])
stubs = (render / "GlesEffectStubs.cpp").read_text(encoding="utf-8")
water = (render / "GlesWaterFactories.cpp").read_text(encoding="utf-8")

failures = []

def fail(message):
    failures.append(message)

def has_false_return(text, signature):
    pattern = re.escape(signature) + r"\s*\([^)]*\)\s*\{\s*return false;\s*\}"
    if not re.search(pattern, text, re.S):
        fail("missing false return: " + signature)

def namespace_block(text, name):
    match = re.search(r"namespace\s+" + re.escape(name) + r"\s*\{", text)
    if not match:
        fail("missing namespace: " + name)
        return ""
    start = match.end() - 1
    depth = 0
    for index in range(start, len(text)):
        if text[index] == "{":
            depth += 1
        elif text[index] == "}":
            depth -= 1
            if depth == 0:
                return text[start + 1:index]
    fail("unterminated namespace: " + name)
    return ""

for signature in (
    "bool PosixDevice9::Commit_Terrain_Lighting",
    "bool PosixRenderer_Main_View",
    "bool PosixRenderer_Capture_Main_View",
    "bool PosixGpuParticles_Context",
):
    has_false_return(stubs, signature)

namespaces = {
    "SunShadow": ("Begin", "End", "FillSmoke", "CasterEffects", "Parameters",
                  "ReceivesView", "OwnsSceneShadows", "EnterScene", "ReceiversExcluded"),
    "RenderEffects": ("DrawEffectsAvailable", "TakesDrawEffect", "WorldEffectsAvailable"),
    "RenderTeamGlow": ("Available",),
    "RenderWaterFoam": ("Available", "Ready"),
    "RenderPost": ("EnvironmentAvailable", "DistortionAvailable", "ReplacesLegacyBloom"),
}
for namespace, names in namespaces.items():
    block = namespace_block(stubs, namespace)
    for name in names:
        has_false_return(block, "bool " + name)

if not re.search(r"unsigned RequestedDrawEffect\([^)]*\)\s*\{\s*if \(parameters != nullptr\)", stubs, re.S):
    fail("RequestedDrawEffect does not clear its output before returning no effect")
if not re.search(r"unsigned RequestedDrawEffect\([^)]*\)[\s\S]*?return 0;", stubs):
    fail("RequestedDrawEffect does not return the no-effect value")
if "return true;" in stubs or "return TRUE;" in stubs:
    fail("GlesEffectStubs.cpp advertises an effect it does not implement")
if re.search(r"\bgl[A-Z][A-Za-z0-9_]*\s*\(", stubs):
    fail("GlesEffectStubs.cpp calls GL directly instead of using the device path")
if "return true;" in water or "return TRUE;" in water:
    fail("GlesWaterFactories.cpp advertises a hazard-cloud path it does not implement")
if not re.search(r"bool Supported\(\)\s*\{\s*return false;\s*\}", water):
    fail("HazardCloud::Supported does not return false")
if not re.search(r"std::unique_ptr<Layer> CreateLayer\(\)\s*\{\s*return nullptr;\s*\}", water):
    fail("HazardCloud::CreateLayer does not return null")

fallbacks = {
    "W3DScene.cpp": ["!RenderEffects::DrawEffectsAvailable()"],
    "W3DReachOverlay.cpp": ["if( !drawn )", "drawFixedFunction( fields );"],
    "W3DParticleSys.cpp": ["HazardCloud::Supported()", "modernCloudsEnabled()"],
    "Water/W3DWater.cpp": ["RenderWaterFoam::Ready()"],
    "W3DDisplay.cpp": ["RenderParticles::AllowEnhancements"],
    "W3DSnow.cpp": ["RenderPost::EnvironmentAvailable()"],
}
for name, needles in fallbacks.items():
    text = (w3d / name).read_text(encoding="utf-8")
    for needle in needles:
        if needle not in text:
            fail(name + " lost its classic fallback: " + needle)

if failures:
    for failure in failures:
        print("FAIL " + failure)
    sys.exit(1)
print("OK GLES effects are unavailable by design and every classic fallback is present")
PY
