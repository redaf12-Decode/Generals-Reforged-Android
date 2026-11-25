/*
 * Host tests for the Android overlay manifest and completion marker (AndroidOverlayManifest.h).
 *
 * The extraction itself needs Android's AssetManager, but the rules that decide whether a marker
 * may be trusted are pure: the manifest's version, the paths it may name, and the marker's atomic
 * write.  A partial extraction is represented by a marker that was not written (or was removed),
 * which is exactly what AndroidMain.cpp leaves behind when an asset copy fails.
 */
#include "test_harness.h"

#include "../Main/AndroidOverlayManifest.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

namespace {

std::string tempDirectory()
{
    char path[] = "/tmp/zh_overlay_XXXXXX";
    char *made = mkdtemp( path );
    return made != NULL ? std::string( made ) : std::string();
}

bool exists( const std::string &path )
{
    return access( path.c_str(), F_OK ) == 0;
}

}  // namespace

TEST(overlay_manifest_parses_version_and_files)
{
    const AndroidOverlay::Manifest manifest = AndroidOverlay::Parse(
            "#version 1234\nData/INI/Default/Weapon.ini\nArt/Textures/a.tga\n" );
    CHECK_STR( manifest.Version.c_str(), "1234" );
    CHECK_EQ( manifest.Files.size(), (size_t)2 );
    CHECK_STR( manifest.Files[0].c_str(), "Data/INI/Default/Weapon.ini" );
    CHECK_STR( manifest.Files[1].c_str(), "Art/Textures/a.tga" );

    const AndroidOverlay::Manifest comments = AndroidOverlay::Parse( "# a comment\n\nData/x.ini\n" );
    CHECK_EQ( comments.Files.size(), (size_t)1 );
    CHECK_STR( comments.Files[0].c_str(), "Data/x.ini" );
}

TEST(overlay_manifest_without_a_version_is_hashed)
{
    const AndroidOverlay::Manifest one = AndroidOverlay::Parse( "Data/a.ini\n" );
    const AndroidOverlay::Manifest two = AndroidOverlay::Parse( "Data/b.ini\n" );
    CHECK( one.Version.rfind( "manifest-", 0 ) == 0 );
    CHECK( one.Version != two.Version );
    CHECK( AndroidOverlay::Parse( "Data/a.ini\n" ).Version == one.Version );
}

TEST(overlay_manifest_rejects_unsafe_paths)
{
    CHECK( AndroidOverlay::SafeRelative( "Data/INI/a.ini" ) );
    CHECK( AndroidOverlay::SafeRelative( "Art/Textures/a.tga" ) );
    CHECK( !AndroidOverlay::SafeRelative( "" ) );
    CHECK( !AndroidOverlay::SafeRelative( "/etc/passwd" ) );
    CHECK( !AndroidOverlay::SafeRelative( "../outside.ini" ) );
    CHECK( !AndroidOverlay::SafeRelative( "Data/../../outside.ini" ) );
    CHECK( !AndroidOverlay::SafeRelative( "Data//a.ini" ) );
    CHECK( !AndroidOverlay::SafeRelative( "Data/./a.ini" ) );
    CHECK( !AndroidOverlay::SafeRelative( "Data\\a.ini" ) );
}

TEST(overlay_marker_is_atomic_and_version_checked)
{
    const std::string directory = tempDirectory();
    CHECK( !directory.empty() );
    if (directory.empty())
        return;
    const std::string marker = directory + "/.extracted";

    CHECK( !AndroidOverlay::MarkerMatches( AndroidOverlay::ReadMarker( marker ), "v1" ) );
    CHECK( AndroidOverlay::WriteMarkerAtomic( marker, "v1" ) );
    CHECK( exists( marker ) );
    CHECK( !exists( marker + ".tmp" ) );
    CHECK( AndroidOverlay::MarkerMatches( AndroidOverlay::ReadMarker( marker ), "v1" ) );
    CHECK( !AndroidOverlay::MarkerMatches( AndroidOverlay::ReadMarker( marker ), "v2" ) );
    CHECK_STR( AndroidOverlay::MarkerText( "v1" ).c_str(), "#version v1\n" );

    // A write that cannot complete leaves neither a marker nor a temporary file.
    const std::string missing = directory + "/missing/.extracted";
    CHECK( !AndroidOverlay::WriteMarkerAtomic( missing, "v1" ) );
    CHECK( !exists( missing ) );
    CHECK( !exists( missing + ".tmp" ) );

    unlink( marker.c_str() );
    rmdir( directory.c_str() );
}

TEST(overlay_partial_extraction_leaves_no_marker)
{
    const std::string directory = tempDirectory();
    CHECK( !directory.empty() );
    if (directory.empty())
        return;
    const std::string marker = directory + "/.extracted";

    // An old overlay's marker, then the extractor's first step for a new version: remove it.
    CHECK( AndroidOverlay::WriteMarkerAtomic( marker, "old" ) );
    unlink( marker.c_str() );

    // One of two files copied, then the second copy fails: the marker is never written.
    FILE *partial = fopen( (directory + "/first.ini").c_str(), "wb" );
    CHECK( partial != NULL );
    if (partial != NULL)
        fclose( partial );
    CHECK( !AndroidOverlay::MarkerMatches( AndroidOverlay::ReadMarker( marker ), "new" ) );

    // The retry completes both files and only then writes the marker.
    FILE *second = fopen( (directory + "/second.ini").c_str(), "wb" );
    CHECK( second != NULL );
    if (second != NULL)
        fclose( second );
    CHECK( AndroidOverlay::WriteMarkerAtomic( marker, "new" ) );
    CHECK( AndroidOverlay::MarkerMatches( AndroidOverlay::ReadMarker( marker ), "new" ) );

    unlink( (directory + "/first.ini").c_str() );
    unlink( (directory + "/second.ini").c_str() );
    unlink( marker.c_str() );
    rmdir( directory.c_str() );
}
