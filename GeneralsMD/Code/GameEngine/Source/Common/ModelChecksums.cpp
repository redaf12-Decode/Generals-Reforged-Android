/*
**      Command & Conquer Generals Zero Hour(tm)
**      Copyright 2025 Electronic Arts Inc.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

////////////////////////////////////////////////////////////////////////////////
//
//  Common/ModelChecksums.cpp
//
//  Every model's bones place fire points, turret pivots and dock positions in logic, so a model that
//  differs between two machines splits their match.  Each model's bytes go into the checksum as
//  retail resolves it: a loose model beats every archive, and a later patch archive beats an earlier
//  one, but a model in the fork's Reforged*.big counts as the retail copy it covers.  So the rebuilt
//  models are a download a player may skip or switch off (Options > Detailed Models) and Classic
//  Graphics, which mounts none of them, keeps the same checksum.  That holds because
//  Tools/artpack.py only packs a model that keeps every retail bone where retail has it: what the
//  logic reads of a model is its bones, never its meshes.
//
//  Reading all of them is about 375 MB, so what a model hashed to is kept in the user folder against
//  the size and write time of the file it came from, and read again only when that file changes.
//
//  What that cache must not cost is a file-system call per model.  On a phone the install sits on
//  emulated storage, where asking about a file costs on the order of a tenth of a millisecond, and
//  the first version of this pass asked eleven times for each of the 9,555 models - 15.4 seconds of
//  black screen with every byte already cached.  The answers do not depend on the model, though:
//  which models are loose comes from one listing of Art\W3D, and an archive's size and write time are
//  one answer for every model inside it.  So this pass asks the file system a fixed number of
//  questions - one walk per folder, one metadata read per source file - and the rest is in memory.
//  ModelChecksumReport has the per-stage timings that showed where the 15.4 seconds went, and
//  docs/porting/startup-diagnostics.md has the numbers.
//
////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"     // This must go first in EVERY cpp file in the GameEngine
#include "zhio.h"

#if !defined(_WIN32)
#include <unistd.h>             // getpid, for the cache's scratch file
#endif

#include "Common/ModelChecksums.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/AsciiString.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/LocalFileSystem.h"
#include "Common/XferCRC.h"
#include "Common/crc.h"
#include "Lib/Clock.h"

#include <map>
#include <vector>

//-------------------------------------------------------------------------------------------------
/** Clock_Ticks as milliseconds, for the stages this pass reports. */
static Real ticksToMs( long long ticks )
{
        const long long rate = Clock_Ticks_Per_Second();
        return rate > 0 ? (Real)( (double)ticks * 1000.0 / (double)rate ) : 0.0f;
}

//-------------------------------------------------------------------------------------------------
/** What a model's bytes hashed to, and the size and write time of the file they were read out of:
        * the archive the model resolved to, or the loose model itself. */
//-------------------------------------------------------------------------------------------------
struct ModelChecksum
{
        FileInfo source;
        UnsignedInt crc;
};
typedef std::map<std::string, ModelChecksum> ModelChecksumMap;  ///< keyed "source|model"

static const char *MODEL_CHECKSUM_CACHE = "ModelChecksums.txt";

/* The first line names the format; a file without it, or of another format, is read as no file at all.
         v4.0.0 trusted every line on size and write time alone, so the folder in Documents, which outlives
         every reinstall, carried a model's CRC from one install into the next, and a clean install was
         refused every online join as "another version" until the player deleted the folder.  Format 2 keys
         a line on the archive's full path, so two installs sharing one folder no longer share lines.

         Format 3 drops the build fingerprint this line used to carry.  It made every APK update throw the
         whole cache away and read all 375 MB of models again - seconds of black screen on a phone - while
         the per-line key (the source's full path, size and write time) already proves whether the bytes
         behind a model are the ones that were hashed.  A build that changes how a model resolves changes
         that key and misses; one that changes how the CRC is computed must bump this number. */
static const Int MODEL_CHECKSUM_FORMAT = 3;

static AsciiString modelChecksumCacheHeader( void )
{
        AsciiString header;
        header.format( "ModelChecksums %d", MODEL_CHECKSUM_FORMAT );
        return header;
}

/** The source as a line keys it: the archive or loose model's full path, not the one relative to the
        * install the file system mounted it under.  currentDirectory is TheLocalFileSystem's answer, read
        * once for the whole pass rather than once per model. */
static std::string modelChecksumSourceKey( const AsciiString &source, const AsciiString &currentDirectory )
{
        const char *s = source.str();
        if (s[0] == '\\' || s[0] == '/' || (s[0] != 0 && s[1] == ':'))
                return std::string( s );
        std::string key;
        key.reserve( currentDirectory.getLength() + 1 + source.getLength() );
        key.append( currentDirectory.str(), currentDirectory.getLength() );
#if defined(_WIN32)
        key.append( "\\" );
#else
        key.append( "/" );
#endif
        key.append( s );
        return key;
}

//-------------------------------------------------------------------------------------------------
/** One source file's answer to "what are your size and write time", kept for every model that
        * resolves to it.  An archive answers once for all of its models, so a start asks about the twenty
        * archives rather than about 9,555 models. */
//-------------------------------------------------------------------------------------------------
struct ModelSourceInfo
{
        ModelSourceInfo() : known( FALSE ), key() { memset( &info, 0, sizeof( info ) ); }

        Bool known;                     ///< the source exists and its metadata was read
        FileInfo info;
        std::string key;        ///< "<full path>|", the prefix every model in this source keys its line with
};

//-------------------------------------------------------------------------------------------------
/** The cache, read whole.  A torn line - a copy killed mid-write - is skipped, so the model behind it
        * is read again; the write below moves a whole file over the old one so a reader never sees half. */
//-------------------------------------------------------------------------------------------------
static void readModelChecksumCache( const AsciiString &cachePath, ModelChecksumMap &cache, ModelChecksumReport &report )
{
        long long mark = Clock_Ticks();
        FILE *cacheFile = zh_fopen( cachePath.str(), "r" );
        long long now = Clock_Ticks();
        report.stages[ MODEL_CRC_CACHE_OPEN ].ms += ticksToMs( now - mark );
        report.stages[ MODEL_CRC_CACHE_OPEN ].reads = cacheFile != NULL ? 1 : 0;
        mark = now;
        if (cacheFile == NULL)
                return;         // the first start on this machine, or the file was deleted

        std::string contents;
        char buffer[ 64 * 1024 ];
        for (;;)
        {
                const size_t got = fread( buffer, 1, sizeof( buffer ), cacheFile );
                if (got == 0)
                        break;
                contents.append( buffer, got );
        }
        fclose( cacheFile );

        now = Clock_Ticks();
        report.stages[ MODEL_CRC_CACHE_READ ].ms += ticksToMs( now - mark );
        report.stages[ MODEL_CRC_CACHE_READ ].bytes = (long long)contents.size();
        mark = now;

        const char *at = contents.c_str();
        const char *end = at + contents.size();
        const char *lineEnd = (const char *)memchr( at, '\n', (size_t)( end - at ) );
        AsciiString header( std::string( at, lineEnd != NULL ? (size_t)( lineEnd - at ) : (size_t)( end - at ) ).c_str() );
        header.trim();
        if (header != modelChecksumCacheHeader())
        {
                DEBUG_LOG(( "ModelChecksums.txt is from another build or format ('%s'); every model is read again\n", header.str() ));
                report.stages[ MODEL_CRC_CACHE_PARSE ].ms += ticksToMs( Clock_Ticks() - mark );
                return;
        }
        if (lineEnd == NULL)
        {
                report.stages[ MODEL_CRC_CACHE_PARSE ].ms += ticksToMs( Clock_Ticks() - mark );
                return;
        }
        at = lineEnd + 1;

        while (at < end)
        {
                lineEnd = (const char *)memchr( at, '\n', (size_t)( end - at ) );
                const char *lineStop = lineEnd != NULL ? lineEnd : end;

                /* "%08X %d %d %d %d <key>", the five numbers this file is written with.  strtol rather than
                   sscanf: the same fields, and sscanf spends five microseconds a line on a phone. */
                ModelChecksum entry;
                memset( &entry, 0, sizeof( entry ) );
                const char *p = at;
                char *after = NULL;
                Bool torn = FALSE;
                entry.crc = (UnsignedInt)strtoul( p, &after, 16 );
                if (after == p) torn = TRUE;
                else
                {
                        p = after;
                        entry.source.sizeHigh = (Int)strtol( p, &after, 10 );
                        if (after == p) torn = TRUE; else p = after;
                }
                if (!torn)
                {
                        entry.source.sizeLow = (Int)strtol( p, &after, 10 );
                        if (after == p) torn = TRUE; else p = after;
                }
                if (!torn)
                {
                        entry.source.timestampHigh = (Int)strtol( p, &after, 10 );
                        if (after == p) torn = TRUE; else p = after;
                }
                if (!torn)
                {
                        entry.source.timestampLow = (Int)strtol( p, &after, 10 );
                        if (after == p) torn = TRUE; else p = after;
                }
                if (!torn)
                {
                        while (p < lineStop && (*p == ' ' || *p == '\t'))
                                ++p;
                        if (p >= lineStop)
                                torn = TRUE;
                        else
                                cache[ std::string( p, (size_t)( lineStop - p ) ) ] = entry;
                }
                if (torn)
                        ++report.stages[ MODEL_CRC_CACHE_PARSE ].rejected;

                if (lineEnd == NULL)
                        break;
                at = lineEnd + 1;
        }

        report.stages[ MODEL_CRC_CACHE_PARSE ].models = (Int)cache.size();
        report.stages[ MODEL_CRC_CACHE_PARSE ].ms += ticksToMs( Clock_Ticks() - mark );
}

//-------------------------------------------------------------------------------------------------
/** Written beside and moved over the old one, so a second copy starting at the same moment reads
        * one whole file or the other and never half of each. */
//-------------------------------------------------------------------------------------------------
static void writeModelChecksumCache( const AsciiString &cachePath, const ModelChecksumMap &cache, ModelChecksumReport &report )
{
        AsciiString scratchPath;
#if defined(_WIN32)
        scratchPath.format( "%s.%u", cachePath.str(), (UnsignedInt)GetCurrentProcessId() );
#else
        scratchPath.format( "%s.%u", cachePath.str(), (UnsignedInt)getpid() );
#endif

        FILE *cacheFile = zh_fopen( scratchPath.str(), "w" );
        if (cacheFile == NULL)
                return;         // a read-only user folder costs the next start a full read, nothing else

        fprintf( cacheFile, "%s\n", modelChecksumCacheHeader().str() );
        for( ModelChecksumMap::const_iterator it = cache.begin(); it != cache.end(); ++it )
        {
                const ModelChecksum &entry = it->second;
                fprintf( cacheFile, "%08X %d %d %d %d %s\n", entry.crc, entry.source.sizeHigh, entry.source.sizeLow,
                        entry.source.timestampHigh, entry.source.timestampLow, it->first.c_str() );
        }
        fclose( cacheFile );
        if (!TheLocalFileSystem->moveFileReplacing( scratchPath.str(), cachePath.str() ))
                TheLocalFileSystem->deleteFile( scratchPath.str() );            // another copy holds it open; its own write will do
}

static Bool isSameFile( const FileInfo &left, const FileInfo &right )
{
        return left.sizeHigh == right.sizeHigh && left.sizeLow == right.sizeLow
                && left.timestampHigh == right.timestampHigh && left.timestampLow == right.timestampLow;
}

static void reportExample( ModelChecksumReport &report, const AsciiString &model, const char *reason )
{
        if (report.exampleCount >= ModelChecksumReport::MAX_EXAMPLES)
                return;
        ModelChecksumReport::Example &example = report.examples[ report.exampleCount++ ];
        snprintf( example.model, ARRAY_SIZE( example.model ), "%s", model.str() );
        snprintf( example.reason, ARRAY_SIZE( example.reason ), "%s", reason );
}

ModelChecksumReport::ModelChecksumReport()
{
        models = read = cached = unreadable = invalidated = looseModels = sources = 0;
        exampleCount = 0;
        memset( examples, 0, sizeof( examples ) );
        memset( stages, 0, sizeof( stages ) );
}

const Char *modelChecksumStageName( Int stage )
{
        static const char *const names[ MODEL_CRC_STAGE_COUNT ] =
        {
                "MODEL_CRC_CACHE_OPEN",
                "MODEL_CRC_CACHE_READ",
                "MODEL_CRC_CACHE_PARSE",
                "MODEL_CRC_MODEL_ENUMERATION",
                "MODEL_CRC_CACHE_LOOKUP",
                "MODEL_CRC_FILE_METADATA",
                "MODEL_CRC_CACHE_VALIDATION",
                "MODEL_CRC_CRC_CALCULATION",
                "MODEL_CRC_CACHE_UPDATE",
                "MODEL_CRC_CACHE_WRITE",
                "MODEL_CRC_TOTAL",
        };
        return stage >= 0 && stage < MODEL_CRC_STAGE_COUNT ? names[ stage ] : "MODEL_CRC_UNKNOWN";
}

//-------------------------------------------------------------------------------------------------
/** Every model and fork texture, hashed into xferCRC.  See the file header for why a model is hashed
        * as retail resolves it, and why the answers the file system gives about *which* files exist are
        * asked once for a folder and once for a source file rather than once for every model. */
//-------------------------------------------------------------------------------------------------
void checksumModelsInto( XferCRC &xferCRC, const std::set<std::string> &forkTextures,
        const AsciiString &userDataDirectory, ModelChecksumReport *reportOut )
{
        ModelChecksumReport report;
        ModelChecksumReport &out = reportOut != NULL ? *reportOut : report;
        AsciiString cachePath = userDataDirectory;
        cachePath.concat( MODEL_CHECKSUM_CACHE );
        const long long started = Clock_Ticks();
        long long mark = started;
        #define MODEL_CRC_END_STAGE( index ) do { const long long modelCrcNow = Clock_Ticks(); \
                out.stages[ index ].ms += ticksToMs( modelCrcNow - mark ); mark = modelCrcNow; } while (0)

        // ---- the cache ----
        ModelChecksumMap cache;
        readModelChecksumCache( cachePath, cache, out );

        // ---- which models there are ----
        mark = Clock_Ticks();
        /* The local roots first, as FileSystem::getFileListInDirectory asks them, so a name both hold keeps
           the local spelling.  What the local walk answers is also the answer to "is this model loose?" for
           every model in it: the same resolution doesFileExist would do, asked once for the folder. */
        FilenameList looseModels;
        TheLocalFileSystem->getFileListInDirectory( AsciiString::TheEmptyString, AsciiString( "Art\\W3D\\" ),
                AsciiString( "*.w3d" ), looseModels, TRUE );
        FilenameList models = looseModels;
        TheArchiveFileSystem->getFileListInDirectory( AsciiString::TheEmptyString, AsciiString( "Art\\W3D\\" ),
                AsciiString( "*.w3d" ), models, TRUE );

        std::vector<AsciiString> files( models.begin(), models.end() );
        const size_t modelCount = files.size();

        /* The fork's own loose textures go in after the models, loose only: of a name EA ships, the fork's
           copy is the one loose file the game draws (FileSystem::looseTextureRefused), so an edited one has
           to refuse the join like an edited model.  Their folder is listed once too, for the same reason. */
        FilenameList looseTextures;
        if (!forkTextures.empty())
        {
                TheLocalFileSystem->getFileListInDirectory( AsciiString::TheEmptyString, AsciiString( "Art\\Textures\\" ),
                        AsciiString( "*" ), looseTextures, FALSE );
                for( std::set<std::string>::const_iterator it = forkTextures.begin(); it != forkTextures.end(); ++it )
                {
                        AsciiString texture( "art\\textures\\" );
                        texture.concat( it->c_str() );
                        files.push_back( texture );
                }
        }
        out.stages[ MODEL_CRC_MODEL_ENUMERATION ].models = (Int)files.size();
        out.stages[ MODEL_CRC_MODEL_ENUMERATION ].hits = (Int)looseModels.size();
        MODEL_CRC_END_STAGE( MODEL_CRC_MODEL_ENUMERATION );

        // ---- the pass ----
        const AsciiString currentDirectory = TheLocalFileSystem->getCurrentDirectory();
        std::map<std::string, ModelSourceInfo> sources;
        ModelChecksumMap current;
        Int modelsRead = 0;
        Int modelsReused = 0;
        Int modelsCounted = 0;

        for( size_t i = 0; i < files.size(); ++i )
        {
                AsciiString model = files[ i ];
                model.toLower();

                const Bool loose = looseModels.find( model ) != looseModels.end()
                        || ( i >= modelCount && looseTextures.find( model ) != looseTextures.end() );
                // a fork texture with no loose copy is drawn from nowhere the CRC could vouch for: left out
                AsciiString source;
                if (loose)
                        source = model;
                else if (i < modelCount)
                        source = TheArchiveFileSystem->getRetailArchiveFilenameForFile( model );
                if (source.isEmpty())
                        continue;               // only a Reforged archive has it, so a player without one has nothing to hash
                ++modelsCounted;
                if (loose)
                        ++out.looseModels;

                ModelChecksum entry;
                memset( &entry, 0, sizeof( entry ) );

                // ---- the source's size and write time: one file system call per source, not per model ----
                std::map<std::string, ModelSourceInfo>::iterator known = sources.find( std::string( source.str() ) );
                if (known == sources.end())
                {
                        ModelSourceInfo fresh;
                        fresh.known = TheLocalFileSystem->getFileInfo( source, &fresh.info );
                        fresh.key = modelChecksumSourceKey( source, currentDirectory );
                        fresh.key.append( "|" );
                        known = sources.insert( std::make_pair( std::string( source.str() ), fresh ) ).first;
                        ++out.stages[ MODEL_CRC_FILE_METADATA ].metadataOps;
                        ++out.stages[ MODEL_CRC_FILE_METADATA ].misses;
                }
                else
                {
                        ++out.stages[ MODEL_CRC_FILE_METADATA ].hits;
                }
                Bool sourceKnown = known->second.known;
                entry.source = known->second.info;
                MODEL_CRC_END_STAGE( MODEL_CRC_FILE_METADATA );

                // ---- is there a line for it, and does it still describe the file? ----
                std::string key( known->second.key );
                key.append( model.str() );

                ModelChecksumMap::const_iterator cached = cache.find( key );
                if (cached != cache.end())
                        ++out.stages[ MODEL_CRC_CACHE_LOOKUP ].hits;
                else
                        ++out.stages[ MODEL_CRC_CACHE_LOOKUP ].misses;
                MODEL_CRC_END_STAGE( MODEL_CRC_CACHE_LOOKUP );

                Bool reused = FALSE;
                if (sourceKnown && cached != cache.end())
                {
                        if (isSameFile( cached->second.source, entry.source ))
                        {
                                entry.crc = cached->second.crc;
                                reused = TRUE;
                                ++modelsReused;
                                ++out.stages[ MODEL_CRC_CACHE_VALIDATION ].hits;
                        }
                        else
                        {
                                ++out.stages[ MODEL_CRC_CACHE_VALIDATION ].rejected;
                                ++out.invalidated;
                                reportExample( out, model, "the file behind it changed" );
                        }
                }
                else if (sourceKnown)
                {
                        ++out.stages[ MODEL_CRC_CACHE_VALIDATION ].misses;
                }
                MODEL_CRC_END_STAGE( MODEL_CRC_CACHE_VALIDATION );

                if (!reused)
                {
                        // the loose master, never the Reforged batch copy TheFileSystem may hand the renderer instead
                        File *file = loose ? TheLocalFileSystem->openFile( model.str(), File::READ ) : TheArchiveFileSystem->openRetailFile( model );
                        if (file != NULL)
                        {
                                Int fileSize = file->size();
                                char *contents = file->readEntireAndClose();
                                CRC modelCRC;
                                modelCRC.computeCRC( contents, fileSize );
                                delete [] contents;
                                entry.crc = modelCRC.get();
                                ++modelsRead;
                                ++out.stages[ MODEL_CRC_CRC_CALCULATION ].reads;
                                out.stages[ MODEL_CRC_CRC_CALCULATION ].bytes += fileSize;
                        }
                        else
                        {
                                // There but not readable: a build's copy into Run\Art\W3D holding it, a lock, no rights.
                                // Its name goes in with no bytes, so this start's CRC refuses every join rather than
                                // vouching for a file nobody read, and it stays out of the cache to be read next start.
                                DEBUG_LOG(( "INI CRC: %s would not open; counted as unread, so this start's CRC matches no one's\n", model.str() ));
                                entry.crc = 0;
                                sourceKnown = FALSE;            // never vouched for: the next start tries it again
                                ++out.unreadable;
                                reportExample( out, model, "it would not open" );
                        }
                }
                MODEL_CRC_END_STAGE( MODEL_CRC_CRC_CALCULATION );

                if (sourceKnown)
                        current[ key ] = entry;
                MODEL_CRC_END_STAGE( MODEL_CRC_CACHE_UPDATE );

                xferCRC.xferUser( const_cast<char *>( model.str() ), model.getLength() );
                xferCRC.xferUnsignedInt( &entry.crc );
        }

        mark = Clock_Ticks();
        if (modelsRead > 0)
        {
                writeModelChecksumCache( cachePath, current, out );
                out.stages[ MODEL_CRC_CACHE_WRITE ].models = (Int)current.size();
        }
        MODEL_CRC_END_STAGE( MODEL_CRC_CACHE_WRITE );

        out.models = modelsCounted;
        out.read = modelsRead;
        out.cached = modelsReused;
        out.sources = (Int)sources.size();
        out.stages[ MODEL_CRC_FILE_METADATA ].models = modelsCounted;
        out.stages[ MODEL_CRC_CACHE_LOOKUP ].models = modelsCounted;
        out.stages[ MODEL_CRC_CACHE_VALIDATION ].models = modelsCounted;
        out.stages[ MODEL_CRC_CRC_CALCULATION ].models = modelsRead;
        out.stages[ MODEL_CRC_CACHE_UPDATE ].models = (Int)current.size();
        out.stages[ MODEL_CRC_TOTAL ].models = modelsCounted;
        out.stages[ MODEL_CRC_TOTAL ].reads = out.stages[ MODEL_CRC_CRC_CALCULATION ].reads;
        out.stages[ MODEL_CRC_TOTAL ].bytes = out.stages[ MODEL_CRC_CRC_CALCULATION ].bytes;
        out.stages[ MODEL_CRC_TOTAL ].rejected = out.invalidated;
        out.stages[ MODEL_CRC_TOTAL ].hits = out.cached;
        out.stages[ MODEL_CRC_TOTAL ].misses = out.read;
        out.stages[ MODEL_CRC_TOTAL ].metadataOps = out.stages[ MODEL_CRC_FILE_METADATA ].metadataOps;
        out.stages[ MODEL_CRC_TOTAL ].ms = ticksToMs( Clock_Ticks() - started );
        #undef MODEL_CRC_END_STAGE
}
