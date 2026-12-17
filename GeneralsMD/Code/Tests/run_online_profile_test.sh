#!/usr/bin/env bash
# The account the launcher shows is the engine's own record of the sign-in: the engine writes
# GeneralsOnline/LauncherOnline.ini at every sign-in result and at a sign-out, and the launcher reads
# it.  The two halves live in different languages, so a key renamed on one side alone is a card that
# silently empties; this guard reads both sources and pins the file, the states, the keys and the
# page that draws them.
#   bash GeneralsMD/Code/Tests/run_online_profile_test.sh
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)

python3 - "$ROOT" <<'PY' || exit 2
import os
import re
import sys

root = sys.argv[1]


def read(*parts):
    with open(os.path.join(root, *parts), encoding="utf-8") as handle:
        return handle.read()


def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)


engine = read("GeneralsMD", "Code", "GameEngine", "Source", "GameNetwork", "Online", "OnlinePeer.cpp")
store = read("android", "app", "src", "main", "kotlin", "com", "ports", "zerohourreforged", "online",
             "OnlineSignInStore.kt")
models = read("android", "app", "src", "main", "kotlin", "com", "ports", "zerohourreforged", "online",
              "OnlineModels.kt")
page = read("android", "app", "src", "main", "kotlin", "com", "ports", "zerohourreforged", "ui",
            "screens", "launcher", "OnlinePage.kt")
strings = read("android", "app", "src", "main", "res", "values", "strings.xml")
strings_ar = read("android", "app", "src", "main", "res", "values-ar", "strings.xml")

# One file, one folder, named the same on both sides: the engine writes it under the user data
# directory, the launcher reads it out of GeneralsOnline beside the tokens.
require(engine, 'static const char *ONLINE_LAUNCHER_FILE = "GeneralsOnline\\\\LauncherOnline.ini";',
        "the engine's launcher file")
require(store, 'const val STATUS_FILE = "LauncherOnline.ini"', "the launcher's status file name")
require(store, "const val TOKEN_DIRECTORY = \"GeneralsOnline\"", "the launcher's session folder")

# The three states the engine writes and the launcher parses.
writer = engine[engine.index("void OnlineWriteLauncherStatus("):]
for state in ("signedin", "signedout", "failed"):
    require(writer, '"%s"' % state, "the writer's %s state" % state)
    require(store, '"%s" -> OnlineSignInState' % state, "the launcher's %s state" % state)

# Every sign-in result writes it: the success, the refusal, and the sign-out that erases the token.
require(engine, 'DEBUG_LOG(("[ONLINE] auth ok nick=%s id=%lld token=%d\\n"', "the auth.ok log line")
require(engine, 'OnlineWriteLauncherStatus( "signedin" );', "the sign-in writes the account")
require(engine, 'OnlineWriteLauncherStatus( "failed" );', "the refusal writes its code")
require(engine, 'OnlineWriteLauncherStatus( "signedout" );', "the sign-out takes the card away")
require(engine, "if (token.isEmpty())\n\t\tOnlineWriteLauncherStatus( \"signedout\" );",
        "a forgotten token is a sign-out")

# The keys the launcher reads must be keys the writer writes, or the card silently empties.
written = {k.lower() for k in re.findall(r'p\["([A-Za-z]+)"\] =', writer)}
read_keys = {k.lower() for k in re.findall(r'keys\["([A-Za-z]+)"\]', store)}
missing = sorted(k for k in read_keys if k not in written and k != "elo")
if missing:
    print("FAIL the launcher reads keys the engine never writes: %s" % ", ".join(missing))
    sys.exit(2)
unread = sorted(k for k in written if k not in read_keys and k not in ("vip", "platform"))
if unread:
    print("FAIL the engine writes keys the launcher never reads: %s" % ", ".join(unread))
    sys.exit(2)

# The card itself: the state, the nick, the standing, the record and the server, each optional
# because a server sends only what it keeps.
require(models, "internal data class OnlineProfile(", "the profile model")
require(models, "internal enum class OnlineSignInState { SIGNED_IN, SIGNED_OUT, FAILED }",
        "the three states")
require(models, "val profile: OnlineProfile? = null", "the page's state carries the profile")
require(page, "private fun AccountCard(profile: OnlineProfile)", "the page's account card")
for string in ("online_account_nick", "online_account_standing", "online_account_rating",
               "online_account_record_value", "online_account_server", "online_account_failed",
               "online_account_failed_reason"):
    require(page, "R.string.%s" % string, "the page's %s" % string)
    require(strings, 'name="%s"' % string, "the English %s" % string)
    require(strings_ar, 'name="%s"' % string, "the Arabic %s" % string)

print("OK the account the launcher shows is the one the engine signed in")
PY
