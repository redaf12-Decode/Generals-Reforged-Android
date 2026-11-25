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
#include <string>
#include <unistd.h>
#include <vector>

namespace AndroidOverlay {

/** The manifest's version and the files it requires.  Version is empty only for an empty text. */
struct Manifest
{
    std::string Version;
    std::vector<std::string> Files;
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
        const size_t end = text.find( '\n' );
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
        manifest.Files.push_back( line );
    }
    return manifest;
}

/** What a completed extraction's marker contains. */
inline std::string MarkerText( const std::string &version )
{
    return "#version " + version + "\n";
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

/** Writes the marker through a temporary file and a rename, so a marker that exists is a marker
 *  for a completed extraction, never one an interrupted write left half done. */
inline bool WriteMarkerAtomic( const std::string &path, const std::string &version )
{
    const std::string temporary = path + ".tmp";
    FILE *fp = fopen( temporary.c_str(), "wb" );
    if (fp == NULL)
        return false;
    const std::string text = MarkerText( version );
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

}  // namespace AndroidOverlay

#endif  // ANDROID_OVERLAY_MANIFEST_H
