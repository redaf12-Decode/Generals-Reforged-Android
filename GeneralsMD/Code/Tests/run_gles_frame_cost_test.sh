#!/usr/bin/env bash
# Source guards for the GLES frame's own cost: a frame must not query GL, read the frame back, or
# search program keys to fill in diagnostics nobody asked for.  The check needs no device and no
# compiler.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
DEV="$ROOT/GeneralsMD/Code/GameEngineDevice/Source"

python3 - "$DEV" <<'PY' || exit 2
import sys

dev = sys.argv[1]

def read(*parts):
    with open("/".join(parts), encoding="utf-8") as handle:
        return handle.read()

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)

def fail(what):
    print("FAIL %s" % what)
    sys.exit(2)

def body_of(text, signature):
    start = text.index(signature)
    end = text.index("\nRenderResult GlesDevice9::", start + len(signature))
    return text[start:end]

device = read(dev, "PosixDevice", "Render", "GlesDevice9.cpp")

# Present is the frame: it may not ask GL anything, and it may not wait for the frame it just drew.
present = body_of(device, "RenderResult GlesDevice9::Present(")
if "GetIntegerv(" in present:
    fail("Present queries GL state every frame")
if "api.ReadPixels(" in present:
    fail("Present reads the frame back every frame")
# The frame sample is the one read-back of the frame; it runs only when diagnostics are enabled.
sample_call = present.find("Sample_Frame(presentTarget, sample);")
if sample_call < 0:
    fail("Present no longer samples the frame at all")
guard = present.rfind("if (DiagnosticsEnabled) {", 0, sample_call)
if guard < 0 or sample_call - guard > 200:
    fail("the frame sample is not gated on DiagnosticsEnabled")

# The frame-target line prints what GL holds, but it only looks when cached state changed.
report = body_of(device, "void GlesDevice9::Report_Frame_Target()")
key_check = report.find("if (ReportedFrameTargetKey == targetKey) {")
first_query = report.find("api.GetIntegerv(")
if key_check < 0:
    fail("Report_Frame_Target has no cached-state key")
if first_query < 0:
    fail("Report_Frame_Target no longer reads the state it reports")
if key_check > first_query:
    fail("Report_Frame_Target queries GL before it checks the key")

# The alpha rule asks the context, which read the config once, not GL once a frame.
opaque = device[device.index("void GlesDevice9::Make_Default_Opaque()"):
                device.index("void GlesDevice9::Clear_Default_Colour()")]
if "GetIntegerv(" in opaque:
    fail("Make_Default_Opaque queries the alpha width every frame")
require(opaque, "Gl.AlphaBits()", "the alpha rule uses the width the context read")

# Three substring scans per draw became one classification of what is left.
draw = body_of(device, "RenderResult GlesDevice9::Gpu_Draw(")
terrain = draw.find("} else if (terrainFvf) {")
water = draw.find('program.Key.find("water")')
if terrain < 0 or water < 0 or water < terrain:
    fail("the water key is searched before terrain and shadows are classified")

# The line's key is a format string and an argument list, and this function has shipped a mismatch
# before (47 conversions for 48 arguments), which shifts every field after it instead of failing the
# build.  The conversions and the arguments are counted against each other here.
start = report.index("snprintf(targetKey")
call = report[start:report.index(");", start) + 2]
formats = []
args = []
for line in call.split("\n")[1:]:
    stripped = line.strip()
    if stripped.startswith('"'):
        formats.append(stripped)
    elif stripped and not stripped.startswith('"'):
        args.append(stripped)
literals = "".join(formats)
conversions = literals.count("%")
# Every literal but the last is followed by a comma on its own line; the arguments follow the last.
argument_text = " ".join(args)
argument_count = argument_text.count(",") - argument_text.count("sizeof(targetKey)") + 1
if conversions != argument_count:
    fail("the frame-target key has %d conversions for %d arguments" % (conversions, argument_count))
if conversions < 30:
    fail("the frame-target key counted only %d conversions; the count is not reading the format" % conversions)

print("OK frame cost guards: no per-frame query, opt-in sample, keyed report, no per-draw scans")
PY
