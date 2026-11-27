/*
 * AndroidOverlayManifest.h - the overlay manifest and its completion marker, without Android types.
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * AndroidMain.cpp extracts assets/overlay into internal storage and records completion in
 * .extracted.  The rules that decide whether that marker may be trusted - the manifest's version,
 * the paths it may name, and the marker's own format - live here so they can be tested on the host
 * with no device and no AssetManager.
 */
#ifndef ANDROID_OVERLAY_MANIFEST_H
#define ANDROID_OVERLAY_MANIFEST_H

#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace AndroidOverlay {

/** One manifest entry: the path, and the size/hash the packager recorded when it could. */
struct Entry
{
    std::string Path;
    unsigned long long Size = 0;
    bool HasSize = false;
    std::string Sha256;
    bool HasHash = false;
};

/** The manifest's version and the files it requires.  Version is empty only for an empty text. */
struct Manifest
{
    std::string Version;
    std::vector<std::string> Files;        // Path for every entry, kept for the stage-1 tests
    std::vector<Entry> Entries;
};

/** A path the extractor may write: relative, '/'-separated, no '.', '..' or empty part. */
inline bool SafeRelative( const std::string &relative )
{
    if (relative.empty() || relative[0] == '/' || relative.find( '\\' ) != std::string::npos)
        return false;
    size_t start = 0;
    for (;;)
    {
        const size_t end = relative.find( '/', start );
        const std::string part = relative.substr( start, end == std::string::npos ? std::string::npos : end - start );
        if (part.empty() || part == "." || part == "..")
            return false;
        if (end == std::string::npos)
            return true;
        start = end + 1;
    }
}

/** The manifest's "#version <v>" line when the packager wrote one, else a hash of the text, so a
 *  changed file list still invalidates a marker from a manifest without a version. */
inline std::string VersionFromText( const std::string &text )
{
    if (text.rfind( "#version ", 0 ) == 0)
    {
        const size_t end = text.find_first_of( "\r\n" );
        const std::string version = text.substr( 9, end == std::string::npos ? std::string::npos : end - 9 );
        if (!version.empty())
            return version;
    }
    unsigned long long hash = 1469598103934665603ULL;
    for (size_t i = 0; i < text.size(); ++i)
    {
        hash ^= (unsigned char)text[i];
        hash *= 1099511628211ULL;
    }
    char version[40];
    snprintf( version, sizeof( version ), "manifest-%016llx", hash );
    return version;
}

/** The manifest's version and its file list; comment and empty lines are not files. */
inline Manifest Parse( const std::string &text )
{
    Manifest manifest;
    manifest.Version = VersionFromText( text );
    size_t start = 0;
    while (start < text.size())
    {
        size_t end = text.find( '\n', start );
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr( start, end - start );
        start = end + 1;
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase( line.size() - 1 );
        if (line.empty() || line[0] == '#')
            continue;
        Entry entry;
        const size_t firstTab = line.find( '\t' );
        if (firstTab == std::string::npos)
        {
            entry.Path = line;
        }
        else
        {
            entry.Path = line.substr( 0, firstTab );
            const size_t secondTab = line.find( '\t', firstTab + 1 );
            const std::string size = line.substr( firstTab + 1,
                    secondTab == std::string::npos ? std::string::npos : secondTab - firstTab - 1 );
            if (!size.empty())
            {
                char *end = NULL;
                const unsigned long long parsed = strtoull( size.c_str(), &end, 10 );
                if (end != NULL && *end == 0)
                {
                    entry.Size = parsed;
                    entry.HasSize = true;
                }
            }
            if (secondTab != std::string::npos)
            {
                const std::string hash = line.substr( secondTab + 1 );
                if (hash.size() == 64)
                {
                    entry.Sha256 = hash;
                    entry.HasHash = true;
                }
            }
        }
        manifest.Files.push_back( entry.Path );
        manifest.Entries.push_back( entry );
    }
    return manifest;
}

/** Whether an extracted entry is a regular file of the recorded size.  The hash is checked by
 *  AndroidMain.cpp, where the SHA-256 implementation is linked. */
inline bool VerifySize( const std::string &directory, const Entry &entry, std::string &reason )
{
    const std::string path = directory + "/" + entry.Path;
    struct stat info;
    if (lstat( path.c_str(), &info ) != 0)
    {
        reason = path + ": missing";
        return false;
    }
    if (!S_ISREG( info.st_mode ))
    {
        reason = path + ": not a regular file";
        return false;
    }
    if (entry.HasSize && (unsigned long long)info.st_size != entry.Size)
    {
        reason = path + ": expected " + std::to_string( entry.Size ) + " bytes, found "
                + std::to_string( (unsigned long long)info.st_size );
        return false;
    }
    return true;
}

/** What a completed extraction's marker contains. */
inline std::string MarkerText( const std::string &version )
{
    return "#version " + version + "\n";
}

/** What a verified file looked like when its hash was checked: enough to skip hashing it again
 *  while nothing about it changed.  Any write updates the modification time, and a truncation
 *  changes the size, so a file that still matches its stamp has not been replaced by a partial or
 *  damaged copy.  A file that does not match is hashed again. */
struct Stamp
{
    std::string Path;
    unsigned long long Size = 0;
    long long ModifiedNs = 0;
    std::string Sha256;
};

/** A file's size and modification time in nanoseconds; FALSE when it is not a regular file. */
inline bool StatFile( const std::string &path, unsigned long long &size, long long &modifiedNs )
{
    struct stat info;
    if (stat( path.c_str(), &info ) != 0 || !S_ISREG( info.st_mode ))
        return false;
    size = (unsigned long long)info.st_size;
#if defined(__APPLE__)
    modifiedNs = (long long)info.st_mtimespec.tv_sec * 1000000000LL + (long long)info.st_mtimespec.tv_nsec;
#else
    modifiedNs = (long long)info.st_mtim.tv_sec * 1000000000LL + (long long)info.st_mtim.tv_nsec;
#endif
    return true;
}

/** The stamp of a file just verified against {@code sha256}, or FALSE when it cannot be stat'ed. */
inline bool MakeStamp( const std::string &directory, const Entry &entry, const std::string &sha256,
        Stamp &stamp )
{
    stamp.Path = entry.Path;
    stamp.Sha256 = sha256;
    return StatFile( directory + "/" + entry.Path, stamp.Size, stamp.ModifiedNs );
}

/** The stamps a marker records: "#stamp <path>\t<size>\t<mtime_ns>\t<sha256>" lines.  They follow
 *  the version line, which is all MarkerMatches reads, so an older reader still accepts the marker
 *  and simply verifies every file the slow way. */
inline std::vector<Stamp> ParseStamps( const std::string &markerText )
{
    std::vector<Stamp> stamps;
    size_t start = 0;
    while (start < markerText.size())
    {
        size_t end = markerText.find( '\n', start );
        if (end == std::string::npos)
            end = markerText.size();
        std::string line = markerText.substr( start, end - start );
        start = end + 1;
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase( line.size() - 1 );
        if (line.rfind( "#stamp ", 0 ) != 0)
            continue;
        const size_t firstTab = line.find( '\t', 7 );
        if (firstTab == std::string::npos)
            continue;
        const size_t secondTab = line.find( '\t', firstTab + 1 );
        if (secondTab == std::string::npos)
            continue;
        const size_t thirdTab = line.find( '\t', secondTab + 1 );
        if (thirdTab == std::string::npos)
            continue;
        Stamp stamp;
        stamp.Path = line.substr( 7, firstTab - 7 );
        stamp.Size = strtoull( line.substr( firstTab + 1, secondTab - firstTab - 1 ).c_str(), NULL, 10 );
        stamp.ModifiedNs = strtoll( line.substr( secondTab + 1, thirdTab - secondTab - 1 ).c_str(), NULL, 10 );
        stamp.Sha256 = line.substr( thirdTab + 1 );
        if (!stamp.Path.empty() && stamp.Sha256.size() == 64)
            stamps.push_back( stamp );
    }
    return stamps;
}

/** Whether the stamp still describes the file the manifest names: same size, same modification
 *  time, and the hash the manifest recorded. */
inline bool StampCurrent( const Stamp &stamp, const std::string &directory, const Entry &entry )
{
    if (!entry.HasHash || stamp.Sha256 != entry.Sha256)
        return false;
    unsigned long long size = 0;
    long long modifiedNs = 0;
    if (!StatFile( directory + "/" + entry.Path, size, modifiedNs ))
        return false;
    return size == stamp.Size && modifiedNs == stamp.ModifiedNs;
}

/** The marker text of a completed extraction: the version line, then one stamp per verified file. */
inline std::string MarkerTextWithStamps( const std::string &version, const std::vector<Stamp> &stamps )
{
    std::string text = MarkerText( version );
    char line[160];
    for (size_t i = 0; i < stamps.size(); ++i)
    {
        text += "#stamp ";
        text += stamps[i].Path;
        snprintf( line, sizeof( line ), "\t%llu\t%lld\t", stamps[i].Size, stamps[i].ModifiedNs );
        text += line;
        text += stamps[i].Sha256;
        text += "\n";
    }
    return text;
}

/** Whether this marker text records the completion of exactly this version. */
inline bool MarkerMatches( const std::string &markerText, const std::string &version )
{
    if (version.empty())
        return false;
    std::string line = markerText;
    const size_t end = line.find( '\n' );
    if (end != std::string::npos)
        line.erase( end );
    while (!line.empty() && line[line.size() - 1] == '\r')
        line.erase( line.size() - 1 );
    return line == "#version " + version;
}

/** The marker's text, or "" when there is no marker. */
inline std::string ReadMarker( const std::string &path )
{
    FILE *fp = fopen( path.c_str(), "rb" );
    if (fp == NULL)
        return std::string();
    std::string text;
    char buffer[256];
    size_t read;
    while ((read = fread( buffer, 1, sizeof( buffer ), fp )) > 0)
        text.append( buffer, read );
    fclose( fp );
    return text;
}

/** Writes text through a temporary file and a rename, so a marker that exists is a marker for a
 *  completed extraction, never one an interrupted write left half done. */
inline bool WriteTextAtomic( const std::string &path, const std::string &text )
{
    const std::string temporary = path + ".tmp";
    FILE *fp = fopen( temporary.c_str(), "wb" );
    if (fp == NULL)
        return false;
    bool ok = fwrite( text.data(), 1, text.size(), fp ) == text.size();
    if (fflush( fp ) != 0)
        ok = false;
    if (fsync( fileno( fp ) ) != 0)
        ok = false;
    if (fclose( fp ) != 0)
        ok = false;
    if (!ok || rename( temporary.c_str(), path.c_str() ) != 0)
    {
        unlink( temporary.c_str() );
        return false;
    }
    return true;
}

/** Writes the marker for a completed extraction of {@code version}. */
inline bool WriteMarkerAtomic( const std::string &path, const std::string &version )
{
    return WriteTextAtomic( path, MarkerText( version ) );
}

}  // namespace AndroidOverlay

#endif  // ANDROID_OVERLAY_MANIFEST_H
