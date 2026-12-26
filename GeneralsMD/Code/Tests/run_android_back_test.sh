#!/usr/bin/env bash
# Host checks for the Android Back/Escape contract and the touch catalog's one-key-per-entry rule.
#
#   1. The phone's Back is the game's Escape.  NativeActivity.onBackPressed injects KEY_ESCAPE
#      through SDLActivity's own key entry points, with the same delayed up an on-screen tap gets,
#      so the engine runs its normal "cancel what you are doing, then toggle the quit menu" path.
#      The manifest turns off the OnBackInvokedCallback API so that override is the one called.
#   2. Nothing traps Back before the activity sees it: SdlGameEngine.cpp no longer sets
#      SDL_HINT_ANDROID_TRAP_BACK_BUTTON, and the engine still maps SDL_SCANCODE_ESCAPE to DIK_ESCAPE
#      so the injected key opens the quit menu.
#   3. TouchKeyCatalog offers one entry per physical key.  The old nine-entry modifier tab had
#      "Ctrl" and "L-Ctrl" both on KEYCODE_CTRL_LEFT (and the same for Alt/Shift); the unsided
#      names are modifier flags, not primary keys, so the tab now has six sided entries and the
#      picker cannot show two buttons that press the same keycode.  A layout saved with the old
#      unsided name still loads its key.
#
# These are source pins: they need no device, no JDK and no Android build, and they fail before a
# long build can hide a regression in the wiring.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
JAVA="$ROOT/android/app/src/main/java/com/ports/zerohourreforged"
NATIVE="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlGameEngine.cpp"
KEYTABLE="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/GameClient/SdlKeyTable.cpp"
MANIFEST="$ROOT/android/app/src/main/AndroidManifest.xml"
CATALOG="$JAVA/TouchKeyCatalog.java"

fail()
{
	echo "FAIL $1"
	exit 1
}

ok()
{
	echo "OK $1"
}

need()
{
	grep -qF -- "$2" "$1" || fail "$3"
}

need_regex()
{
	grep -qE -- "$2" "$1" || fail "$3"
}

need_not()
{
	if grep -qF -- "$2" "$1"; then
		fail "$3"
	fi
}

# The activity block only: the manifest also contains other activities, so the back-callback opt-out
# has to be on NativeActivity itself.
awk '
	/android:name="com\.ports\.zerohourreforged\.NativeActivity"/ { inblock = 1 }
	inblock {
		if (index($0, "enableOnBackInvokedCallback=\"false\"")) found = 1
		if ($0 ~ /\/>/) {
			if (!found) exit 1
			inblock = 0
		}
	}
	END { if (inblock) exit 1 }
' "$MANIFEST" || fail "NativeActivity does not turn off the OnBackInvokedCallback API"

need "$JAVA/NativeActivity.java" 'public void onBackPressed()' \
	"NativeActivity does not override onBackPressed"
need "$JAVA/NativeActivity.java" 'sendEscapeToGame();' \
	"onBackPressed does not route to the game's Escape"
need "$JAVA/NativeActivity.java" 'SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_ESCAPE);' \
	"the Back path does not inject Escape down"
need "$JAVA/NativeActivity.java" 'uiHandler.postDelayed(escapeKeyUp, TouchKeyPresser.TAP_HOLD_MS);' \
	"the Escape down has no delayed up with the touch tap's hold"
need "$JAVA/NativeActivity.java" 'SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_ESCAPE);' \
	"the Escape path does not release Escape"
need "$JAVA/NativeActivity.java" 'private void releaseEscapeKey()' \
	"there is no way to release a synthetic Escape"
need "$JAVA/NativeActivity.java" 'releaseEscapeKey();' \
	"pause/teardown does not release a synthetic Escape"
if [ "$(grep -c 'releaseEscapeKey();' "$JAVA/NativeActivity.java")" -lt 2 ]; then
	fail "releaseEscapeKey is not called from both pause and teardown"
fi
need "$JAVA/NativeActivity.java" 'if (escapeKeyDown)' \
	"a Back pressed during the synthetic key's hold is not ignored"
need "$JAVA/NativeActivity.java" '!engineRunning' \
	"the Back path can fire before the engine is running"

# The engine must still map Escape to the pause key, and must not trap the platform's Back first.
need_regex "$KEYTABLE" 'SDL_SCANCODE_ESCAPE.*DIK_ESCAPE' \
	"the engine no longer maps SDL Escape to the pause key"
need_not "$NATIVE" 'SDL_HINT_ANDROID_TRAP_BACK_BUTTON' \
	"the engine still traps Android Back before NativeActivity sees it"

# The catalog: one entry per keycode, six sided modifiers, ESC offered, BACK not offered as a key.
dups=$(grep -o 'new Entry(KeyEvent.KEYCODE_[A-Z_0-9]*' "$CATALOG" | sed 's/.*KEYCODE_//' | sort | uniq -d)
if [ -n "$dups" ]; then
	fail "the catalog offers the same keycode twice: $dups"
fi
ok "the catalog offers no duplicate keycode"

modifiers=$(grep -c 'GROUP_MODIFIER)' "$CATALOG")
if [ "$modifiers" -ne 6 ]; then
	fail "the modifier tab has $modifiers entries, expected 6 sided entries"
fi
need "$CATALOG" '"L-Ctrl", GROUP_MODIFIER' "L-Ctrl is not offered"
need "$CATALOG" '"R-Ctrl", GROUP_MODIFIER' "R-Ctrl is not offered"
need "$CATALOG" '"L-Alt", GROUP_MODIFIER' "L-Alt is not offered"
need "$CATALOG" '"R-Alt", GROUP_MODIFIER' "R-Alt is not offered"
need "$CATALOG" '"L-Shift", GROUP_MODIFIER' "L-Shift is not offered"
need "$CATALOG" '"R-Shift", GROUP_MODIFIER' "R-Shift is not offered"
if grep -Eq '"(Ctrl|Alt|Shift)", GROUP_MODIFIER' "$CATALOG"; then
	fail "the catalog still offers an unsided modifier as a primary key"
fi
ok "the modifier tab offers each physical side once"

need "$CATALOG" 'KeyEvent.KEYCODE_ESCAPE, "ESC", GROUP_SPECIAL' \
	"the catalog no longer offers ESC as a game key"
need "$CATALOG" 'KeyEvent.KEYCODE_BACK,' \
	"the catalog no longer refuses BACK as a system key"

# A saved layout may still carry the old unsided "Ctrl" name on the left key; the catalog still
# offers that key as "L-Ctrl", so the reader's isSelectable() accepts it and readButton keeps
# the key and label rather than dropping the button.
need "$JAVA/TouchControlConfig.java" 'isSelectable(rawKey)' \
	"the layout reader no longer validates keys through the catalog"
need "$JAVA/TouchControlConfig.java" 'String label = item.optString("label"' \
	"the layout reader no longer preserves the saved label"

echo "OK Back is Escape, the engine maps it, and the catalog has one entry per key"