/*
**      Copyright 2026 İlyas Akın
**      Additional terms under GNU GPL section 7 apply: see LICENSE.md.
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
/*
 * checksumModels (Common/ModelChecksums.cpp) over the real PosixLocalFileSystem and a real
 * ArchiveFileSystem, with archives that serve bytes from memory instead of from a .big.
 *
 * Two things are checked here, and the second is the reason the file exists.  The first is what the
 * checksum means: every model and the fork's loose textures, the loose copy over the archive's, the
 * retail bytes rather than the rebuilt batch's, and a changed file read again rather than vouched
 * for.  The second is what a start costs: the pass asks the file system about a *folder* and a
 * *source file*, never about a model.  On a phone the install is on emulated storage, where a
 * metadata call costs on the order of a tenth of a millisecond, and the first version of this pass
 * made eleven of them for each of 9,555 models - 15.4 seconds of black screen with every byte
 * already in its cache.  The counters below are what would have caught that: with fifty models in
 * one archive a start asks about that archive once, not fifty times.
 *
 * Run on a scratch folder the harness gives this binary (ctest's, under the build tree).
 */
#include "PreRTS.h"             // the engine's headers have to be read in its own order

#include "test_harness.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "Common/ArchiveFile.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/AsciiString.h"
#include "Common/FileSystem.h"
#include "Common/ModelChecksums.h"
#include "Common/RAMFile.h"
#include "Common/XferCRC.h"
#include "Common/file.h"
#include "PosixDevice/Common/PosixLocalFileSystem.h"

#include "posixpath.h"

namespace {

// ---- the scratch install, and the folder the game would call its user data ----

void makeDirectory( const std::string &path )
{
        mkdir( path.c_str(), 0777 );
}

void writeFile( const std::string &path, const std::string &bytes )
{
        FILE *file = fopen( path.c_str(), "wb" );
        CHECK( file != NULL );
        if (file == NULL)
                return;
        fwrite( bytes.data(), 1, bytes.size(), file );
        fclose( file );
}

std::string readFile( const std::string &path )
{
        std::string contents;
        FILE *file = fopen( path.c_str(), "rb" );
        if (file == NULL)
                return contents;
        char buffer[ 4096 ];
        size_t got;
        while ((got = fread( buffer, 1, sizeof( buffer ), file )) > 0)
                contents.append( buffer, got );
        fclose( file );
        return contents;
}

Bool fileExists( const std::string &path )
{
        struct stat info;
        return stat( path.c_str(), &info ) == 0;
}

/// The install folder, absolute, and the user folder inside it: one per test, emptied first.
std::string g_install;
std::string g_user;

void newInstall( const char *name )
{
        static std::string base;                // the folder ctest gave this binary; the install is under it
        if (base.empty())
        {
                char here[ 4096 ];
                if (getcwd( here, sizeof( here ) ) != NULL)
                        base = here;
        }
        g_install = base + "/scratch-modelchecksums-" + name;
        g_user = g_install + "/user";
        const std::string command = "rm -rf '" + g_install + "'";
        if (system( command.c_str() ) != 0)
                CHECK( false );
        makeDirectory( g_install );
        makeDirectory( g_user );
        if (chdir( g_install.c_str() ) != 0)
                CHECK( false );
}

std::string installPath( const char *relative )
{
        return g_install + "/" + relative;
}

void makeInstallFolders( void )
{
        makeDirectory( installPath( "Art" ) );
        makeDirectory( installPath( "Art/W3D" ) );
        makeDirectory( installPath( "Art/Textures" ) );
}

// ---- a local file system that answers as the real one and counts what the pass asked it ----

class CountingLocalFileSystem : public PosixLocalFileSystem
{
public:
        mutable int metadataCalls;              ///< getFileInfo: size and write time
        mutable int existenceProbes;    ///< doesFileExist: the per-model question this pass no longer asks
        mutable int listings;                   ///< getFileListInDirectory: one per folder, not one per model
        mutable int opens;

        CountingLocalFileSystem() : metadataCalls( 0 ), existenceProbes( 0 ), listings( 0 ), opens( 0 ) {}

        void resetCounts( void )
        {
                metadataCalls = existenceProbes = listings = opens = 0;
        }

        virtual Bool getFileInfo( const AsciiString &filename, FileInfo *fileInfo ) const
        {
                ++metadataCalls;
                return PosixLocalFileSystem::getFileInfo( filename, fileInfo );
        }
        virtual Bool doesFileExist( const Char *filename ) const
        {
                ++existenceProbes;
                return PosixLocalFileSystem::doesFileExist( filename );
        }
        virtual void getFileListInDirectory( const AsciiString &currentDirectory, const AsciiString &originalDirectory,
                const AsciiString &searchName, FilenameList &filenameList, Bool searchSubdirectories ) const
        {
                ++listings;
                PosixLocalFileSystem::getFileListInDirectory( currentDirectory, originalDirectory, searchName,
                        filenameList, searchSubdirectories );
        }
        virtual File *openFile( const Char *filename, Int access )
        {
                ++opens;
                return PosixLocalFileSystem::openFile( filename, access );
        }
};

// ---- an archive that lists names and serves the bytes it was given, and a file system holding them ----

class MemoryArchive : public ArchiveFile
{
public:
        MemoryArchive( const char *const *paths, const std::string *bytes )
        {
                m_file = NULL;          // ArchiveFile's constructor leaves it and its destructor closes it
                for( Int i = 0; paths[ i ] != NULL; ++i )
                {
                        const char *slash = strrchr( paths[ i ], '\\' );
                        ArchivedFileInfo info;
                        info.m_filename = slash + 1;
                        info.m_filename.toLower();
                        addFile( AsciiString( std::string( paths[ i ], slash + 1 ).c_str() ), &info );
                        m_bytes[ servedName( paths[ i ] ) ] = bytes[ i ];
                }
        }
        /// a name the archive lists and cannot serve: what a locked or half-copied archive looks like
        void listOnly( const char *path )
        {
                const char *slash = strrchr( path, '\\' );
                ArchivedFileInfo info;
                info.m_filename = slash + 1;
                info.m_filename.toLower();
                addFile( AsciiString( std::string( path, slash + 1 ).c_str() ), &info );
        }
        virtual Bool getFileInfo( const AsciiString &, FileInfo * ) const { return FALSE; }
        virtual File *openFile( const Char *name, Int )
        {
                std::map<std::string, std::string>::const_iterator it = m_bytes.find( servedName( name ) );
                if (it == m_bytes.end())
                        return NULL;
                RAMFile *file = newInstance( RAMFile );
                if (!file->openFromMemory( it->second.data(), (Int)it->second.size(), AsciiString( name ) ))
                {
                        file->deleteInstance();
                        return NULL;
                }
                file->deleteOnClose();
                return file;
        }
        virtual void closeAllFiles( void ) {}
        virtual AsciiString getName( void ) { return AsciiString::TheEmptyString; }
        virtual AsciiString getPath( void ) { return AsciiString::TheEmptyString; }
        virtual void setSearchPriority( Int ) {}
        virtual void close( void ) {}

private:
        static std::string servedName( const char *name )
        {
                std::string s( name );
                for( size_t i = 0; i < s.size(); ++i )
                        s[ i ] = ( s[ i ] == '/' ) ? '\\' : (char)tolower( (unsigned char)s[ i ] );
                return s;
        }
        std::map<std::string, std::string> m_bytes;
};

class TestArchiveFileSystem : public ArchiveFileSystem
{
public:
        virtual void init( void ) {}
        virtual void update( void ) {}
        virtual void reset( void ) {}
        virtual void postProcessLoad( void ) {}
        virtual ArchiveFile *openArchiveFile( const Char * ) { return NULL; }
        virtual void closeArchiveFile( const Char * ) {}
        virtual void closeAllArchiveFiles( void ) {}
        virtual void closeAllFiles( void ) {}
        virtual Bool loadBigFilesFromDirectory( AsciiString, AsciiString, Bool, Bool ) { return FALSE; }

        /// a retail archive: it answers for the models it holds, and for those no later one overrides
        void mountRetail( ArchiveFile *archive, const char *name, Bool overwrite )
        {
                loadIntoDirectoryTree( archive, AsciiString( name ), overwrite );
                m_archiveFileMap[ AsciiString( name ) ] = archive;
        }
        /// one of the fork's rebuilt-model archives: it is what the renderer draws, and the model is
        /// still hashed as the retail archive below it resolves it
        void mountRebuilt( ArchiveFile *archive, const char *name ) { mountOverRetail( archive, AsciiString( name ) ); }
};

// ---- one start ----

struct Launch
{
        Launch() : crc( 0 ) {}

        ModelChecksumReport report;
        UnsignedInt crc;
};

Launch start( CountingLocalFileSystem &local, TestArchiveFileSystem &archives,
        const std::set<std::string> &forkTextures )
{
        TheLocalFileSystem = &local;
        TheArchiveFileSystem = &archives;
        PosixPath_Forget_All();         // a start is a new process: no listing it made survives into this one
        local.resetCounts();

        Launch launch;
        XferCRC xfer;
        xfer.open( AsciiString( "model checksums" ) );
        checksumModelsInto( xfer, forkTextures, AsciiString( ( g_user + "/" ).c_str() ), &launch.report );
        launch.crc = xfer.getCRC();
        return launch;
}

std::string cachePath( void )
{
        return g_user + "/ModelChecksums.txt";
}

/// The cache's own scratch file, left behind by a write that was killed: it must never be there after a start.
Bool scratchLeftBehind( void )
{
        char command[ 512 ];
        snprintf( command, sizeof( command ), "ls '%s'/ModelChecksums.txt.* 2>/dev/null | wc -l", g_user.c_str() );
        FILE *listing = popen( command, "r" );
        if (listing == NULL)
                return FALSE;
        int count = 0;
        if (fscanf( listing, "%d", &count ) != 1)
                count = 0;
        pclose( listing );
        return count != 0;
}

}  // namespace

/* The models of one archive, cold then warm: the first start reads every one of them and writes the
   cache, the second reads none of them and reaches the same checksum.  The archive is asked about
   itself once, not once per model, and no model is probed for existence at all - the two counts the
   15.4-second start would have failed. */
TEST(model_checksum_reads_a_model_once_and_a_source_once)
{
        newInstall( "warm" );
        makeInstallFolders();
        writeFile( installPath( "W3DZH.big" ), "not a real .big, only its size and write time are read" );

        static const char *const models[] = {
                "Art\\W3D\\AVTank.w3d", "Art\\W3D\\AVRanger.w3d", "Art\\W3D\\Sub\\NBGattling.w3d",
                "Art\\W3D\\Sub\\Deep\\CINE_Plane.w3d", NULL };
        static const std::string bytes[] = { "tank bones", "ranger bones", "gatling bones", "plane bones" };

        {
                TestArchiveFileSystem archives;
                archives.mountRetail( new MemoryArchive( models, bytes ), "W3DZH.big", FALSE );
                CountingLocalFileSystem local;

                const Launch cold = start( local, archives, std::set<std::string>() );
                CHECK_EQ( cold.report.models, 4 );
                CHECK_EQ( cold.report.read, 4 );
                CHECK_EQ( cold.report.cached, 0 );
                CHECK_EQ( cold.report.sources, 1 );
                CHECK_EQ( cold.report.unreadable, 0 );
                CHECK_EQ( cold.report.looseModels, 0 );
                // one listing of Art\W3D, one metadata read for the archive, and not one probe per model
                CHECK_EQ( local.listings, 1 );
                CHECK_EQ( local.metadataCalls, 1 );
                CHECK_EQ( local.existenceProbes, 0 );
                CHECK_EQ( local.opens, 0 );                     // all four came out of the archive
                CHECK_EQ( cold.report.stages[ MODEL_CRC_CRC_CALCULATION ].reads, 4 );
                CHECK_EQ( cold.report.stages[ MODEL_CRC_FILE_METADATA ].metadataOps, 1 );
                CHECK( fileExists( cachePath() ) );
                CHECK( !scratchLeftBehind() );

                const Launch warm = start( local, archives, std::set<std::string>() );
                CHECK_EQ( warm.report.models, 4 );
                CHECK_EQ( warm.report.read, 0 );
                CHECK_EQ( warm.report.cached, 4 );
                CHECK_EQ( warm.crc, cold.crc );
                CHECK_EQ( local.metadataCalls, 1 );             // still one: the archive, not its four models
                CHECK_EQ( local.existenceProbes, 0 );
                CHECK_EQ( local.opens, 0 );                     // nothing was read a second time
                CHECK_EQ( warm.report.stages[ MODEL_CRC_CRC_CALCULATION ].reads, 0 );
                CHECK_EQ( warm.report.stages[ MODEL_CRC_CRC_CALCULATION ].bytes, 0 );
                CHECK_EQ( warm.report.stages[ MODEL_CRC_CACHE_LOOKUP ].hits, 4 );
                CHECK_EQ( warm.report.stages[ MODEL_CRC_CACHE_VALIDATION ].rejected, 0 );
        }
        TheLocalFileSystem = NULL;
        TheArchiveFileSystem = NULL;
}

/* Fifty models in one archive: a start asks about that archive once.  This is the shape of the
   measured bug - the old pass asked once per model, 9,555 times over. */
TEST(model_checksum_asks_about_a_file_once_however_many_models_it_holds)
{
        newInstall( "many" );
        makeInstallFolders();
        writeFile( installPath( "W3DZH.big" ), "one archive, fifty models" );

        std::vector<std::string> names;
        std::vector<std::string> contents;
        for( Int i = 0; i < 50; ++i )
        {
                char path[ 64 ];
                snprintf( path, sizeof( path ), "Art\\W3D\\Model%02d.w3d", i );
                names.push_back( path );
                char bytes[ 32 ];
                snprintf( bytes, sizeof( bytes ), "model %02d bones", i );
                contents.push_back( bytes );
        }
        std::vector<const char *> paths;
        for( size_t i = 0; i < names.size(); ++i )
                paths.push_back( names[ i ].c_str() );
        paths.push_back( NULL );

        {
                TestArchiveFileSystem archives;
                archives.mountRetail( new MemoryArchive( &paths[ 0 ], &contents[ 0 ] ), "W3DZH.big", FALSE );
                CountingLocalFileSystem local;

                const Launch cold = start( local, archives, std::set<std::string>() );
                CHECK_EQ( cold.report.models, 50 );
                CHECK_EQ( cold.report.read, 50 );
                CHECK_EQ( local.metadataCalls, 1 );             // the archive, once
                CHECK_EQ( local.existenceProbes, 0 );

                const Launch warm = start( local, archives, std::set<std::string>() );
                CHECK_EQ( warm.report.read, 0 );
                CHECK_EQ( warm.report.cached, 50 );
                CHECK_EQ( warm.crc, cold.crc );
                CHECK_EQ( local.metadataCalls, 1 );
                CHECK_EQ( local.existenceProbes, 0 );
                CHECK_EQ( local.opens, 0 );
        }
        TheLocalFileSystem = NULL;
        TheArchiveFileSystem = NULL;
}

/* A model that changed is read again and only it: the line's size and write time no longer describe
   the file, so the line is rejected, and the checksum moves with the bytes. */
TEST(model_checksum_reads_a_model_whose_file_changed)
{
        newInstall( "changed" );
        makeInstallFolders();
        writeFile( installPath( "Art/W3D/AVTank.w3d" ), "tank bones" );
        writeFile( installPath( "Art/W3D/AVRanger.w3d" ), "ranger bones" );
        writeFile( installPath( "W3DZH.big" ), "an archive holding one model" );
        static const char *const models[] = { "Art\\W3D\\NBGattling.w3d", NULL };
        static const std::string bytes[] = { "gatling bones" };

        {
                TestArchiveFileSystem archives;
                archives.mountRetail( new MemoryArchive( models, bytes ), "W3DZH.big", FALSE );
                CountingLocalFileSystem local;

                const Launch cold = start( local, archives, std::set<std::string>() );
                CHECK_EQ( cold.report.models, 3 );
                CHECK_EQ( cold.report.read, 3 );
                CHECK_EQ( cold.report.looseModels, 2 );

                writeFile( installPath( "Art/W3D/AVTank.w3d" ), "tank bones, returreted" );
                const Launch warm = start( local, archives, std::set<std::string>() );
                CHECK_EQ( warm.report.models, 3 );
                CHECK_EQ( warm.report.read, 1 );
                CHECK_EQ( warm.report.cached, 2 );
                CHECK_EQ( warm.report.invalidated, 1 );
                CHECK_NE( warm.crc, cold.crc );
                CHECK_EQ( warm.report.exampleCount, 1 );
                if (warm.report.exampleCount == 1)
                        CHECK_STR( warm.report.examples[ 0 ].model, "art\\w3d\\avtank.w3d" );
                CHECK_EQ( warm.report.stages[ MODEL_CRC_CACHE_VALIDATION ].rejected, 1 );
                // the loose models are their own sources, so the archive is still asked about once
                CHECK_EQ( local.metadataCalls, 3 );

                // and the start after that reuses the line the previous one wrote
                const Launch settled = start( local, archives, std::set<std::string>() );
                CHECK_EQ( settled.report.read, 0 );
                CHECK_EQ( settled.crc, warm.crc );
        }
        TheLocalFileSystem = NULL;
        TheArchiveFileSystem = NULL;
}

/* A loose model answers for a name a retail archive also holds, and for a name a rebuilt batch
   overrides: the checksum follows the loose master, so changing the archive under it changes
   nothing.  This is the rule the pass used to ask doesFileExist about, model by model. */
TEST(model_checksum_follows_the_loose_master_over_both_archives)
{
        static const char *const retail[] = { "Art\\W3D\\AVTank.w3d", "Art\\W3D\\AVRanger.w3d", NULL };
        static const std::string retailBytes[] = { "retail tank", "retail ranger" };
        static const char *const rebuilt[] = { "Art\\W3D\\AVTank.w3d", NULL };
        static const std::string rebuiltBytes[] = { "rebuilt tank, same bones" };

        // the archive's copy of the tank, no loose file
        newInstall( "archive-only" );
        makeInstallFolders();
        writeFile( installPath( "W3DZH.big" ), "the retail archive" );
        writeFile( installPath( "ReforgedUSA.big" ), "the rebuilt batch" );
        UnsignedInt fromArchive = 0;
        {
                TestArchiveFileSystem archives;
                archives.mountRetail( new MemoryArchive( retail, retailBytes ), "W3DZH.big", FALSE );
                archives.mountRebuilt( new MemoryArchive( rebuilt, rebuiltBytes ), "ReforgedUSA.big" );
                CountingLocalFileSystem local;
                const Launch cold = start( local, archives, std::set<std::string>() );
                CHECK_EQ( cold.report.models, 2 );
                CHECK_EQ( cold.report.looseModels, 0 );
                fromArchive = cold.crc;
        }
        TheLocalFileSystem = NULL;
        TheArchiveFileSystem = NULL;

        // the same, with a loose master of the tank that differs from both archives' copies
        newInstall( "loose" );
        makeInstallFolders();
        writeFile( installPath( "Art/W3D/AVTank.w3d" ), "loose tank bones" );
        writeFile( installPath( "W3DZH.big" ), "the retail archive" );
        writeFile( installPath( "ReforgedUSA.big" ), "the rebuilt batch" );
        {
                TestArchiveFileSystem archives;
                archives.mountRetail( new MemoryArchive( retail, retailBytes ), "W3DZH.big", FALSE );
                archives.mountRebuilt( new MemoryArchive( rebuilt, rebuiltBytes ), "ReforgedUSA.big" );
                CountingLocalFileSystem local;

                const Launch cold = start( local, archives, std::set<std::string>() );
                CHECK_EQ( cold.report.models, 2 );
                CHECK_EQ( cold.report.looseModels, 1 );
                CHECK_EQ( cold.report.read, 2 );
                CHECK_EQ( local.opens, 1 );                     // the loose master, opened through the local roots
                CHECK_NE( cold.crc, fromArchive );

                // the rebuilt batch's copy of the tank is not what was hashed: it can change under the
                // loose master and the checksum stands, because that copy is not read at all
                const Launch warm = start( local, archives, std::set<std::string>() );
                CHECK_EQ( warm.report.read, 0 );
                CHECK_EQ( warm.crc, cold.crc );
        }
        TheLocalFileSystem = NULL;
        TheArchiveFileSystem = NULL;
}

/* The fork's own loose textures are in the checksum - an edited one must refuse the join - and one
   with no loose copy is left out, since there is nothing whose bytes could be vouched for. */
TEST(model_checksum_counts_the_forks_loose_textures)
{
        newInstall( "textures" );
        makeInstallFolders();
        writeFile( installPath( "Art/Textures/reforgedtank.tga" ), "fork texture bytes" );
        writeFile( installPath( "W3DZH.big" ), "an archive with no models at all" );
        static const char *const none[] = { NULL };

        std::set<std::string> forkTextures;
        forkTextures.insert( "reforgedtank.tga" );
        forkTextures.insert( "reforgedabsent.tga" );    // named by the fork, not in this install

        {
                TestArchiveFileSystem archives;
                archives.mountRetail( new MemoryArchive( none, NULL ), "W3DZH.big", FALSE );
                CountingLocalFileSystem local;

                const Launch cold = start( local, archives, forkTextures );
                CHECK_EQ( cold.report.models, 1 );              // the loose one; the absent one is not counted
                CHECK_EQ( cold.report.read, 1 );
                CHECK_EQ( cold.report.looseModels, 1 );
                CHECK_EQ( local.listings, 2 );                  // Art\W3D and Art\Textures, once each

                writeFile( installPath( "Art/Textures/reforgedtank.tga" ), "fork texture bytes, edited" );
                const Launch warm = start( local, archives, forkTextures );
                CHECK_EQ( warm.report.read, 1 );
                CHECK_NE( warm.crc, cold.crc );
        }
        TheLocalFileSystem = NULL;
        TheArchiveFileSystem = NULL;
}

/* A cache written by another format, and a line torn by a copy killed mid-write: neither is trusted,
   and neither changes the checksum - the models behind them are simply read again. */
TEST(model_checksum_ignores_a_foreign_or_torn_cache)
{
        newInstall( "torn" );
        makeInstallFolders();
        writeFile( installPath( "Art/W3D/AVTank.w3d" ), "tank bones" );
        writeFile( installPath( "Art/W3D/AVRanger.w3d" ), "ranger bones" );
        writeFile( installPath( "Art/W3D/AVGattling.w3d" ), "gatling bones" );
        writeFile( installPath( "W3DZH.big" ), "an archive with no models at all" );
        static const char *const none[] = { NULL };

        {
                TestArchiveFileSystem archives;
                archives.mountRetail( new MemoryArchive( none, NULL ), "W3DZH.big", FALSE );
                CountingLocalFileSystem local;

                const Launch cold = start( local, archives, std::set<std::string>() );
                CHECK_EQ( cold.report.models, 3 );
                CHECK_EQ( cold.report.read, 3 );

                // another format's file: no line of it is used
                std::string cache = readFile( cachePath() );
                CHECK( !cache.empty() );
                const std::string foreign = "ModelChecksums 2\n" + cache.substr( cache.find( '\n' ) + 1 );
                writeFile( cachePath(), foreign );
                const Launch ignored = start( local, archives, std::set<std::string>() );
                CHECK_EQ( ignored.report.read, 3 );
                CHECK_EQ( ignored.crc, cold.crc );

                // a line whose tail was lost: that model is read again, the rest are reused
                const std::string whole = readFile( cachePath() );
                writeFile( cachePath(), whole.substr( 0, whole.size() - 8 ) );
                const Launch torn = start( local, archives, std::set<std::string>() );
                CHECK_EQ( torn.report.models, 3 );
                CHECK_EQ( torn.report.read, 1 );
                CHECK_EQ( torn.report.cached, 2 );
                CHECK_EQ( torn.crc, cold.crc );
                CHECK( !scratchLeftBehind() );
        }
        TheLocalFileSystem = NULL;
        TheArchiveFileSystem = NULL;
}

/* A model the archive lists and cannot serve goes into the checksum with no bytes, so the start
   refuses every join rather than vouching for a file nobody read - and it is not written to the
   cache, so the next start tries it again. */
TEST(model_checksum_counts_an_unreadable_model_without_vouching_for_it)
{
        newInstall( "unreadable" );
        makeInstallFolders();
        writeFile( installPath( "W3DZH.big" ), "an archive holding two models and serving one" );
        static const char *const models[] = { "Art\\W3D\\AVTank.w3d", NULL };
        static const std::string bytes[] = { "tank bones" };

        {
                TestArchiveFileSystem archives;
                MemoryArchive *archive = new MemoryArchive( models, bytes );
                archive->listOnly( "Art\\W3D\\NBGattling.w3d" );
                archives.mountRetail( archive, "W3DZH.big", FALSE );
                CountingLocalFileSystem local;

                const Launch cold = start( local, archives, std::set<std::string>() );
                CHECK_EQ( cold.report.models, 2 );              // the one nobody could read is still counted
                CHECK_EQ( cold.report.read, 1 );
                CHECK_EQ( cold.report.cached, 0 );
                CHECK_EQ( cold.report.unreadable, 1 );

                const Launch again = start( local, archives, std::set<std::string>() );
                CHECK_EQ( again.report.unreadable, 1 );         // tried again, not vouched for by the cache
                CHECK_EQ( again.report.read, 0 );
                CHECK_EQ( again.report.cached, 1 );
                CHECK_EQ( again.crc, cold.crc );
        }
        TheLocalFileSystem = NULL;
        TheArchiveFileSystem = NULL;
}
