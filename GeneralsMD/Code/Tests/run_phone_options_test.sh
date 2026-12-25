#!/usr/bin/env bash
#       Copyright 2026 İlyas Akın
#       Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
#       This program is free software: you can redistribute it and/or modify
#       it under the terms of the GNU General Public License as published by
#       the Free Software Foundation, either version 3 of the License, or
#       (at your option) any later version.
#
#       This program is distributed in the hope that it will be useful,
#       but WITHOUT ANY WARRANTY; without even the implied warranty of
#       MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#       GNU General Public License for more details.
#
#       You should have received a copy of the GNU General Public License
#       along with this program.  If not, see <http://www.gnu.org/licenses/>.
# The phone's option ceilings, run against the real catalogue instead of read off it.
#
# run_frame_limit_test.sh greps the sources for the shape of the rule; this compiles the rule's own
# translation units (Common/OptionsCatalog.cpp and Common/GlobalData.cpp, unmodified) into a host
# binary and drives it.  That matters because the two things the ceilings get wrong are not visible in
# a diff: an entry count that offers a level the player's box has no row for, and a value that reaches
# memory past the ceiling through a door nobody thought of (a stored Options.ini, a preset, the menu's
# own widgets).  The catalogue is the one place all those doors pass through, so it is what runs here:
#
#   1. the picture box - a desktop's seven rows ending at 60, a phone's two ending at 30, and every
#      entry of both mapping back onto itself;
#   2. the clamp - a desktop keeps 16x and a High shadow map, a phone reads them as 4x and Medium, and
#      a stored "Anisotropy 0" (the card's own choice, 16x on a recent one) reads as 4x as well;
#   3. the profile itself - forcePhoneOptionsFor( TRUE ) holds every ceiling with -touch off, and
#      forcePhoneOptions() answers to the run: this is the app, which never passes -touch;
#   4. a desktop's run moves nothing at all.
#
# What it does not prove: the menu's own widgets (OptionsMenu.cpp needs the whole shell and GameSpy to
# compile), and anything about a device - no GPU here.  The menu's side is clampOptionValue's, which
# is checked, plus the three source checks run_frame_limit_test.sh keeps.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
CODE="$ROOT/GeneralsMD/Code"

CXX=${CXX:-c++}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

# BuildFingerprint.h is CMake's, and GlobalData's CRC of the executable reads it
mkdir -p "$OUT/include/gamespy/ghttp"
cat > "$OUT/include/BuildFingerprint.h" <<'EOF'
#define BUILD_FINGERPRINT "host"
#define BUILD_BRANCH "host"
#define BUILD_COMMIT "host"
#define BUILD_DATE "host"
EOF
# GlobalData.cpp names ghttp through GameNetwork/GameSpy; nothing here calls it
cat > "$OUT/include/gamespy/ghttp/ghttp.h" <<'EOF'
#ifndef STUB_GHTTP_H
#define STUB_GHTTP_H
extern void ghttpSetProxy( const char *proxy );
#endif
EOF

cat > "$OUT/stubs.cpp" <<'EOF'
#include "Common/UserPreferences.h"
#include "Common/FileSystem.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/GameAudio.h"
#include "GameClient/Mouse.h"
#include "GameClient/View.h"

// the singletons GlobalData's constructor and destructor name; none of them is reached for an option
FileSystem *TheFileSystem = NULL;
ArchiveFileSystem *TheArchiveFileSystem = NULL;
AudioManager *TheAudio = NULL;
Mouse *TheMouse = NULL;
View *TheTacticalView = NULL;

// Common/UserPreferences.cpp's four one-liners, copied verbatim: that file pulls the whole shell and
// GameSpy in, and loadOptionsFromPreferences only needs these
UserPreferences::UserPreferences( void ) { }
UserPreferences::~UserPreferences( void ) { }

AsciiString UserPreferences::getAsciiString(AsciiString key, AsciiString defaultValue) const
{
	UserPreferences::const_iterator it = find(key);
	if (it == end())
		return defaultValue;
	return it->second;
}

Bool UserPreferences::getBool(AsciiString key, Bool defaultValue) const
{
	AsciiString val = getAsciiString(key, AsciiString::TheEmptyString);
	if (val.isEmpty())
		return defaultValue;
	val.toLower();
	return (val == "1" || val == "t" || val == "true" || val == "y" || val == "yes" || val == "ok");
}

Int UserPreferences::getInt(AsciiString key, Int defaultValue) const
{
	AsciiString val = getAsciiString(key, AsciiString::TheEmptyString);
	if (val.isEmpty())
		return defaultValue;
	return atoi(val.str());
}

#define STUBBED_CALL(what) do { \
	printf( "FAIL: the harness reached %s, which it stubs on the understanding that it never runs\n", (what) ); \
	exit( 2 ); } while( 0 )

Bool UserPreferences::load(AsciiString) { STUBBED_CALL( "UserPreferences::load" ); return FALSE; }
Bool UserPreferences::write( void ) { STUBBED_CALL( "UserPreferences::write" ); return FALSE; }

// GlobalData's constructor ends in computeExeCRC, which asks the file system for the MP scripts.  With no
// install behind them these answer "no such file" the way an empty one would, which leaves the CRC a
// fingerprint of nothing - and no option checked here depends on it.
File *FileSystem::openFile( const Char *, Int ) { return NULL; }
Bool FileSystem::doesFileExist( const Char * ) const { return FALSE; }
AsciiString FileSystem::modLooseFile( const AsciiString &, Bool * ) const { return AsciiString::TheEmptyString; }
void FileSystem::setFocus( Int ) { }

#include "Common/CriticalSection.h"
#include "Common/JobSystem.h"
#include "Common/Debug.h"
#include "Common/UnicodeString.h"
#include <stdio.h>
CriticalSection *TheMemoryPoolCriticalSection = NULL;   // ScopedCriticalSection skips a null one
CriticalSection *TheDmaCriticalSection = NULL;
DEBUG_EXTERN_C void ReleaseCrash( const char *reason ) { STUBBED_CALL( reason ? reason : "ReleaseCrash" ); }
Bool JobSystem::isWorkerThread( void ) { return FALSE; }
void JobSystem::noteWorkerAllocation( void ) { }
void UnicodeString::releaseBuffer() { STUBBED_CALL( "UnicodeString::releaseBuffer" ); }
FILE *zh_fopen( const char *path, const char *mode ) { return fopen( path, mode ); }
EOF

cat > "$OUT/phone_options.cpp" <<'EOF'
#include "Common/OptionsCatalog.h"
#include "Common/GlobalData.h"
#include "Common/UserPreferences.h"
#include <stdio.h>

static int failures = 0;
#define CHECK(expr) do { if(!(expr)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #expr); ++failures; } } while(0)
#define CHECK_EQ(a,b) do { if(!((a)==(b))) { printf("FAIL %s:%d %s == %s (%d vs %d)\n", __FILE__, __LINE__, #a, #b, (int)(a), (int)(b)); ++failures; } } while(0)

static GlobalData *savedData;
static void boot(void) { savedData = TheWritableGlobalData; TheWritableGlobalData = NEW GlobalData; }
static void shutdown(void) { delete TheWritableGlobalData; TheWritableGlobalData = savedData; }

int main(void)
{
	// 1. the box sizes: a desktop's box has no 30 row, a phone's has only 60 and 30
	boot();
	const OptionDef *rate = findOptionDef( "FrameRateLimit" );
	CHECK( rate != NULL );
	TheWritableGlobalData->m_touchControls = FALSE;
	CHECK_EQ( optionEntryCount( *rate ), 7 );
	// the row past the box's last is no entry, and reads as Off rather than as a rate nobody picked
	CHECK_EQ( optionValueForEntry( *rate, optionEntryCount( *rate ) ), 0 );
	CHECK_EQ( frameRateLimitForLevel( optionValueForEntry( *rate, optionEntryCount( *rate ) - 1 ) ), 60 );
	CHECK_EQ( optionValueForEntry( *rate, FRAME_RATE_LIMIT_COUNT - 1 ), 0 );
	TheWritableGlobalData->m_touchControls = TRUE;
	CHECK_EQ( optionEntryCount( *rate ), 2 );
	CHECK_EQ( frameRateLimitForLevel( optionValueForEntry( *rate, 0 ) ), 60 );
	CHECK_EQ( frameRateLimitForLevel( optionValueForEntry( *rate, 1 ) ), 30 );
	CHECK_EQ( optionValueForEntry( *rate, 2 ), 0 );
	shutdown();

	// 2. the clamp at every door: the menu's widgets, a stored file, a preset all come through here
	boot();
	const OptionDef *shadow = findOptionDef( "ShadowQuality" );
	const OptionDef *aniso = findOptionDef( "Anisotropy" );
	CHECK( shadow != NULL );
	CHECK( aniso != NULL );
	TheWritableGlobalData->m_touchControls = FALSE;
	CHECK_EQ( clampOptionValue( *shadow, 3 ), 3 );
	CHECK_EQ( clampOptionValue( *aniso, 16 ), 16 );
	CHECK_EQ( clampOptionValue( *aniso, 0 ), 0 );
	TheWritableGlobalData->m_touchControls = TRUE;
	CHECK_EQ( clampOptionValue( *shadow, 3 ), (Int)PHONE_MAX_SHADOW_QUALITY );
	CHECK_EQ( clampOptionValue( *shadow, 1 ), 1 );
	CHECK_EQ( clampOptionValue( *shadow, 0 ), 0 );
	CHECK_EQ( clampOptionValue( *aniso, 16 ), (Int)PHONE_MAX_ANISOTROPY );
	CHECK_EQ( clampOptionValue( *aniso, 0 ), (Int)PHONE_MAX_ANISOTROPY );
	CHECK_EQ( clampOptionValue( *aniso, 2 ), 2 );

	UserPreferences pref;
	pref[ AsciiString( "ShadowQuality" ) ] = AsciiString( "3" );
	pref[ AsciiString( "Anisotropy" ) ] = AsciiString( "16" );
	loadOptionsFromPreferences( pref );
	CHECK_EQ( TheGlobalData->m_shadowQuality, (Int)PHONE_MAX_SHADOW_QUALITY );
	CHECK_EQ( TheGlobalData->m_anisotropyLevel, (Int)PHONE_MAX_ANISOTROPY );
	shutdown();

	// 3. the profile on the app's run: an Android build that never passes -touch
	boot();
	GlobalData *data = TheWritableGlobalData;
	data->m_touchControls = FALSE;
	data->m_shadowQuality = 3;
	data->m_anisotropyLevel = 16;
	data->m_maxParticleCount = 5000;
	data->m_particleCapOverride = 5000;
	data->m_gpuParticleCapacity = 1 << 20;
	data->m_gpuParticleCapacityOverride = 1 << 20;
	data->m_useHeatEffects = TRUE;
	data->m_frameRateLimit = 1;

	// a desktop's run moves nothing
	forcePhoneOptionsFor( FALSE );
	CHECK_EQ( data->m_shadowQuality, 3 );
	CHECK_EQ( data->m_anisotropyLevel, 16 );
	CHECK_EQ( data->m_maxParticleCount, 5000 );
	CHECK_EQ( data->m_frameRateLimit, 1 );
	CHECK( data->m_useHeatEffects );

	forcePhoneOptionsFor( TRUE );
	CHECK_EQ( data->m_shadowQuality, (Int)PHONE_MAX_SHADOW_QUALITY );
	CHECK_EQ( data->m_anisotropyLevel, (Int)PHONE_MAX_ANISOTROPY );
	CHECK_EQ( data->m_maxParticleCount, (Int)PHONE_MAX_PARTICLE_COUNT );
	CHECK_EQ( data->m_particleCapOverride, (Int)PHONE_MAX_PARTICLE_COUNT );
	CHECK_EQ( data->m_gpuParticleCapacity, (Int)PHONE_GPU_PARTICLE_CAPACITY );
	CHECK_EQ( data->m_gpuParticleCapacityOverride, (Int)PHONE_GPU_PARTICLE_CAPACITY );
	CHECK( !data->m_useHeatEffects );
	CHECK_EQ( data->m_frameRateLimit, (Int)FRAME_RATE_LIMIT_60 );
	data->m_anisotropyLevel = 2;
	forcePhoneOptionsFor( TRUE );
	CHECK_EQ( data->m_anisotropyLevel, 2 );

	// forcePhoneOptions is forcePhoneOptionsFor( phoneOptionsThisRun() )
	data->m_shadowQuality = 2;
	forcePhoneOptions();
	CHECK_EQ( data->m_shadowQuality, 2 );
	data->m_touchControls = TRUE;
	forcePhoneOptions();
	CHECK_EQ( data->m_shadowQuality, (Int)PHONE_MAX_SHADOW_QUALITY );
	shutdown();

	printf( failures ? "FAILURES: %d\n" : "phone option checks passed\n", failures );
	return failures ? 1 : 0;
}
EOF

INC=(-I"$OUT/include" -I"$CODE/GameEngine/Include" -I"$CODE/GameEngine/Include/Precompiled"
	-I"$CODE/GameEngineDevice/Include" -I"$CODE/Libraries/Include"
	-I"$CODE/Libraries/Include/Platform/PosixD3D9" -I"$CODE/Libraries/Source/WWVegas"
	-I"$CODE/Libraries/Source/WWVegas/WW3D2" -I"$CODE/Libraries/Source/WWVegas/WWLib"
	-I"$CODE/Libraries/Source/WWVegas/WWMath" -I"$CODE/Libraries/Source/WWVegas/WWDebug"
	-I"$CODE/Libraries/Source/WWVegas/WWSaveLoad" -I"$CODE/Libraries/Source/WWVegas/Wwutil"
	-Wno-unknown-pragmas)

# ZH_BUILD_FINGERPRINT is CMake's too, numeric: GlobalData computes the CRC over UnsignedInt
# ZH_EAGER_VTABLE_STUB_NO_POOL keeps the eager vtable stubs off the memory pool, which needs a device
"$CXX" -std=c++17 -O1 -ffunction-sections -fdata-sections -Wl,--gc-sections \
	-DZH_BUILD_FINGERPRINT=0x12345678 -DZH_EAGER_VTABLE_STUB_NO_POOL "${INC[@]}" \
	"$OUT/phone_options.cpp" "$OUT/stubs.cpp" \
	"$CODE/Tests/gcc_eager_vtable_stubs.cpp" \
	"$CODE/GameEngine/Source/Common/OptionsCatalog.cpp" \
	"$CODE/GameEngine/Source/Common/GlobalData.cpp" \
	"$CODE/GameEngine/Source/Common/System/AsciiString.cpp" \
	"$CODE/GameEngine/Source/Common/System/Snapshot.cpp" \
	"$CODE/GameEngine/Source/Common/System/SubsystemInterface.cpp" \
	"$CODE/GameEngine/Source/Common/RTS/Money.cpp" \
	"$CODE/GameEngine/Source/Common/version.cpp" \
	"$CODE/GameEngine/Source/Common/System/GameMemory.cpp" \
	"$CODE/GameEngine/Source/Common/System/MemoryInit.cpp" \
	"$CODE/GameEngine/Source/Common/System/ExecutableDirectory.cpp" \
	-o "$OUT/phone_options" || {
	echo "the catalogue did not build on this host (it needs g++ and the headers only)" >&2
	exit 2
}
"$OUT/phone_options" || exit 1
