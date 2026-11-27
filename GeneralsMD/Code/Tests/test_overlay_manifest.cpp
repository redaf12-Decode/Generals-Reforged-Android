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
#include <fcntl.h>
#include <sys/stat.h>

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
    CHECK_EQ( manifest.Entries.size(), (size_t)2 );
    CHECK( !manifest.Entries[0].HasSize );
    CHECK( !manifest.Entries[1].HasHash );

    const AndroidOverlay::Manifest comments = AndroidOverlay::Parse( "# a comment\n\nData/x.ini\n" );
    CHECK_EQ( comments.Files.size(), (size_t)1 );
    CHECK_STR( comments.Files[0].c_str(), "Data/x.ini" );

    const std::string hash = std::string( 64, 'a' );
    const AndroidOverlay::Manifest crlf = AndroidOverlay::Parse(
            "#version 77\r\nData/crlf.ini\t0\r\n" );
    CHECK_STR( crlf.Version.c_str(), "77" );
    CHECK_EQ( crlf.Files.size(), (size_t)1 );
    CHECK_STR( crlf.Files[0].c_str(), "Data/crlf.ini" );

    const AndroidOverlay::Manifest sized = AndroidOverlay::Parse(
            "#version 9\nData/x.ini\t12\t" + hash + "\nData/y.ini\t0\n" );
    CHECK_EQ( sized.Entries.size(), (size_t)2 );
    CHECK( sized.Entries[0].HasSize && sized.Entries[0].Size == 12 );
    CHECK( sized.Entries[0].HasHash && sized.Entries[0].Sha256 == hash );
    CHECK( sized.Entries[1].HasSize && sized.Entries[1].Size == 0 );
    CHECK( !sized.Entries[1].HasHash );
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

TEST(overlay_size_and_presence_are_verified)
{
    const std::string directory = tempDirectory();
    CHECK( !directory.empty() );
    if (directory.empty())
        return;

    FILE *file = fopen( (directory + "/Data.ini").c_str(), "wb" );
    CHECK( file != NULL );
    if (file != NULL) {
        fputs( "1234567890", file );
        fclose( file );
    }

    AndroidOverlay::Manifest manifest = AndroidOverlay::Parse( "#version v\nData.ini\t10\n" );
    std::string reason;
    CHECK( AndroidOverlay::VerifySize( directory, manifest.Entries[0], reason ) );

    manifest = AndroidOverlay::Parse( "#version v\nData.ini\t11\n" );
    CHECK( !AndroidOverlay::VerifySize( directory, manifest.Entries[0], reason ) );
    CHECK( reason.find( "expected 11 bytes" ) != std::string::npos );

    manifest = AndroidOverlay::Parse( "#version v\nMissing.ini\n" );
    CHECK( !AndroidOverlay::VerifySize( directory, manifest.Entries[0], reason ) );
    CHECK( reason.find( "missing" ) != std::string::npos );

    unlink( (directory + "/Data.ini").c_str() );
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

// --- The marker's per-file stamps -----------------------------------------------------
//
// A current marker used to be verified by hashing every extracted file on every launch, and the
// overlay carries the fork's art archives: that read gigabytes before the engine started.  The
// marker now records, per file, the size and modification time it had when its hash was checked,
// and a file that still matches is not hashed again.  These tests pin the rule: unchanged is
// current, and any change to the size or the modification time is not.

namespace {

void writeText( const std::string &path, const std::string &text )
{
    FILE *fp = fopen( path.c_str(), "wb" );
    if (fp != NULL)
    {
        fwrite( text.data(), 1, text.size(), fp );
        fclose( fp );
    }
}

/** Sets a file's modification time, so the test does not depend on clock resolution. */
void setModified( const std::string &path, long seconds )
{
    struct timespec times[2];
    times[0].tv_sec = seconds;
    times[0].tv_nsec = 0;
    times[1].tv_sec = seconds;
    times[1].tv_nsec = 0;
    utimensat( AT_FDCWD, path.c_str(), times, 0 );
}

}  // namespace

TEST(overlay_stamp_is_current_until_the_file_changes)
{
    const std::string directory = tempDirectory();
    CHECK( !directory.empty() );
    const std::string path = directory + "/ReforgedTest.big";
    writeText( path, "0123456789" );

    AndroidOverlay::Entry entry;
    entry.Path = "ReforgedTest.big";
    entry.Size = 10;
    entry.HasSize = true;
    entry.Sha256 = std::string( 64, 'a' );
    entry.HasHash = true;

    AndroidOverlay::Stamp stamp;
    CHECK( AndroidOverlay::MakeStamp( directory, entry, entry.Sha256, stamp ) );
    CHECK_EQ( stamp.Size, (unsigned long long)10 );
    CHECK( AndroidOverlay::StampCurrent( stamp, directory, entry ) );

    // The same stamp written into a marker and read back still describes the file.
    const std::string text = AndroidOverlay::MarkerTextWithStamps( "v9", std::vector<AndroidOverlay::Stamp>( 1, stamp ) );
    CHECK( AndroidOverlay::MarkerMatches( text, "v9" ) );
    const std::vector<AndroidOverlay::Stamp> parsed = AndroidOverlay::ParseStamps( text );
    CHECK_EQ( parsed.size(), (size_t)1 );
    CHECK_STR( parsed[0].Path.c_str(), "ReforgedTest.big" );
    CHECK_EQ( parsed[0].Size, (unsigned long long)10 );
    CHECK_EQ( parsed[0].ModifiedNs, stamp.ModifiedNs );
    CHECK_STR( parsed[0].Sha256.c_str(), entry.Sha256.c_str() );
    CHECK( AndroidOverlay::StampCurrent( parsed[0], directory, entry ) );

    // A new modification time: the file has been written since it was hashed, so it is hashed again.
    setModified( path, 1000000 );
    CHECK( !AndroidOverlay::StampCurrent( parsed[0], directory, entry ) );

    // A new size, even with the stamp's time: not current.
    writeText( path, "0123456789x" );
    setModified( path, 1000000 );
    CHECK( !AndroidOverlay::StampCurrent( parsed[0], directory, entry ) );

    // A stamp for a different hash than the manifest asks for is never current.
    AndroidOverlay::Entry other = entry;
    other.Sha256 = std::string( 64, 'b' );
    writeText( path, "0123456789" );
    AndroidOverlay::Stamp fresh;
    CHECK( AndroidOverlay::MakeStamp( directory, other, other.Sha256, fresh ) );
    CHECK( AndroidOverlay::StampCurrent( fresh, directory, other ) );
    CHECK( !AndroidOverlay::StampCurrent( fresh, directory, entry ) );

    // A missing file is not current, so the verifier reports it instead of trusting a stamp.
    unlink( path.c_str() );
    CHECK( !AndroidOverlay::StampCurrent( fresh, directory, other ) );

    rmdir( directory.c_str() );
}

TEST(overlay_marker_without_stamps_still_matches)
{
    // An older marker (version line only) is still a current marker; the stamps simply are not
    // there, so every file is hashed the slow way once and the marker is rewritten with stamps.
    const std::string directory = tempDirectory();
    CHECK( !directory.empty() );
    const std::string marker = directory + "/.extracted";
    CHECK( AndroidOverlay::WriteMarkerAtomic( marker, "1234" ) );
    const std::string text = AndroidOverlay::ReadMarker( marker );
    CHECK( AndroidOverlay::MarkerMatches( text, "1234" ) );
    CHECK_EQ( AndroidOverlay::ParseStamps( text ).size(), (size_t)0 );
    unlink( marker.c_str() );
    rmdir( directory.c_str() );
}
