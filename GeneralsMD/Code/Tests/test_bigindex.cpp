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
 * The BIG archive's directory listing, read through the real Win32BIGFileSystem over a synthetic
 * archive: what it parses, and what parsing it costs.
 *
 * The cost is the reason this file exists.  File::read is one read(2) per call off Windows - the
 * engine builds without stdio buffering - and the listing used to be parsed one byte per call,
 * because a name's length is not known until its NUL.  A phone's start-up log put 3.5 seconds in
 * TheArchiveFileSystem for a few megabytes of names.  The same listing is read here twice, through
 * the same File: once a byte at a time, as the old loop did, and once through the parser the game
 * now uses.  The second has to be several times cheaper than the first, and has to parse the same
 * entries.
 *
 * No game data: the archive is built in a scratch folder from the format's rules, and every entry
 * is read back through the game's own path (getFileInfo, openFile, doesFileExist) rather than
 * through a second parser written here.
 */
#include "PreRTS.h"             // the engine's headers have to be read in its own order

#include "test_harness.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "Common/ArchiveFile.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/AsciiString.h"
#include "Common/GameMemory.h"
#include "Common/FileSystem.h"
#include "Common/LocalFileSystem.h"
#include "Common/file.h"
#include "PosixDevice/Common/PosixLocalFileSystem.h"
#include "Win32Device/Common/Win32BIGFileSystem.h"

#include "Lib/Clock.h"

namespace {

struct Entry
{
        std::string path;       // as the archive spells it, lower case
        std::string payload;
        unsigned int offset;
};

/** Clock_Ticks as milliseconds. */
double millis(long long ticks)
{
        const long long rate = Clock_Ticks_Per_Second();
        return rate > 0 ? (double)ticks * 1000.0 / (double)rate : 0.0;
}

void putBe32(std::string & out, unsigned int value)
{
        out += (char)((value >> 24) & 0xFF);
        out += (char)((value >> 16) & 0xFF);
        out += (char)((value >> 8) & 0xFF);
        out += (char)(value & 0xFF);
}

/** The listing of a BIG is: "BIGF", the file's size, the entry count, then per entry an offset, a
 *  size and a NUL-terminated name with backslash separators; the data follows it.  That is what the
 *  reader parses; nothing here is copied from it. */
std::string buildBig(const std::vector<std::string> & paths, size_t payloadSize, std::vector<Entry> & entries)
{
        std::string listing;
        for (size_t i = 0; i < paths.size(); ++i) {
                std::string payload;
                for (size_t b = 0; b < payloadSize; ++b)
                        payload += (char)('a' + (i * 7 + b) % 26);
                Entry entry;
                entry.path = paths[i];
                entry.payload = payload;
                entry.offset = 0;
                entries.push_back(entry);
        }

        // The listing's length is the header plus each entry's 8 bytes and its name with its NUL.
        size_t listingSize = 16;
        for (size_t i = 0; i < entries.size(); ++i)
                listingSize += 8 + entries[i].path.size() + 1;

        size_t offset = listingSize;
        for (size_t i = 0; i < entries.size(); ++i) {
                entries[i].offset = (unsigned int)offset;
                offset += entries[i].payload.size();
        }

        // "BIGF", the file's size, the entry count, then four bytes the reader steps over: its listing
        // starts at 0x10.
        std::string file = "BIGF";
        putBe32(file, (unsigned int)offset);
        putBe32(file, (unsigned int)entries.size());
        file.append(4, '\0');
        for (size_t i = 0; i < entries.size(); ++i) {
                putBe32(file, entries[i].offset);
                putBe32(file, (unsigned int)entries[i].payload.size());
                file += entries[i].path;
                file += '\0';
        }
        for (size_t i = 0; i < entries.size(); ++i)
                file += entries[i].payload;
        return file;
}

bool writeFile(const std::string & path, const std::string & bytes)
{
        FILE * fp = fopen(path.c_str(), "wb");
        if (fp == NULL)
                return false;
        const bool ok = fwrite(bytes.data(), 1, bytes.size(), fp) == bytes.size();
        return fclose(fp) == 0 && ok;
}

std::string readAll(File * file)
{
        std::string out;
        char buffer[4096];
        Int got;
        while ((got = file->read(buffer, sizeof(buffer))) > 0)
                out.append(buffer, (size_t)got);
        return out;
}

void removeTree(const std::string & path)
{
        struct stat info;
        if (lstat(path.c_str(), &info) != 0)
                return;
        if (!S_ISDIR(info.st_mode)) {
                unlink(path.c_str());
                return;
        }
        DIR * dir = opendir(path.c_str());
        if (dir != NULL) {
                struct dirent * entry;
                while ((entry = readdir(dir)) != NULL) {
                        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
                                continue;
                        removeTree(path + "/" + entry->d_name);
                }
                closedir(dir);
        }
        rmdir(path.c_str());
}

std::string scratchRoot(const char * name)
{
        const char * temp = getenv("TMPDIR");
        std::string base = (temp != NULL && *temp) ? temp : "/tmp";
        if (!base.empty() && base[base.size() - 1] == '/')
                base.erase(base.size() - 1);
        char unique[64];
        snprintf(unique, sizeof(unique), "/%s_%d", name, (int)getpid());
        return base + unique;
}

/** Every test here mounts archives with the game's own reader, so the one memory manager and the one
 *  local file system are set up the way the engine sets them up. */
void bootFileSystem()
{
        static bool booted = false;
        if (booted)
                return;
        initMemoryManager();
        TheLocalFileSystem = NEW PosixLocalFileSystem;
        booted = true;
}

/** How long the same bytes cost one read(2) per byte, which is how the listing was parsed before. */
double byteAtATimeMillis(const std::string & path, long long bytes)
{
        File * fp = TheLocalFileSystem->openFile(path.c_str(), File::READ | File::BINARY);
        if (fp == NULL)
                return -1.0;
        fp->seek(0x10, File::START);
        const long long start = Clock_Ticks();
        char c;
        for (long long i = 0; i < bytes; ++i) {
                if (fp->read(&c, 1) != 1)
                        break;
        }
        const double took = millis(Clock_Ticks() - start);
        fp->close();
        return took;
}

std::vector<std::string> syntheticPaths(size_t count)
{
        static const char * const directories[] = {
                "Art\\W3D\\AVLeopard\\", "Art\\W3D\\AVPaladin\\", "Art\\W3D\\NVBattleMaster\\",
                "Art\\W3D\\CINE\\", "Art\\W3D\\SCI\\", "Art\\Textures\\", "Data\\INI\\Objects\\",
                "Art\\W3D\\GUTankCrusader\\"
        };
        std::vector<std::string> paths;
        for (size_t i = 0; i < count; ++i) {
                char name[64];
                snprintf(name, sizeof(name), "%s%04zu_name_of_a_model.w3d", directories[i % ARRAY_SIZE(directories)], i);
                paths.push_back(name);
        }
        return paths;
}

}  // namespace

// The listing the game parses now costs a fraction of what reading it a byte at a time cost, and it
// holds exactly the entries the archive was built with: every one of a sample opens with the right
// size and the right bytes, and the directory tree the mount builds finds them by path.
TEST(big_index_is_read_in_blocks_and_parses_every_entry)
{
        bootFileSystem();

        const std::string root = scratchRoot("test_bigindex");
        removeTree(root);
        CHECK_EQ(mkdir(root.c_str(), 0755), 0);

        std::vector<Entry> entries;
        const std::vector<std::string> paths = syntheticPaths(8000);
        const std::string bytes = buildBig(paths, 24, entries);
        CHECK_EQ(entries.size(), (size_t)8000);
        CHECK(writeFile(root + "/synthetic.big", bytes));

        // 8000 entries of 8 bytes plus a 42-character name: about 400 KB of listing.
        const long long listingBytes = (long long)entries[0].offset - 0x10;
        CHECK(listingBytes > 300 * 1024);

        char previous[4096];
        CHECK(getcwd(previous, sizeof(previous)) != NULL);
        CHECK_EQ(chdir(root.c_str()), 0);

        const double slowMillis = byteAtATimeMillis("synthetic.big", listingBytes);
        CHECK(slowMillis >= 0.0);

        Win32BIGFileSystem * fs = NEW Win32BIGFileSystem;
        const long long start = Clock_Ticks();
        ArchiveFile * archive = fs->openArchiveFile("synthetic.big");
        const double fastMillis = millis(Clock_Ticks() - start);
        CHECK(archive != NULL);

        printf("  listing %lld KB: %.1f ms a byte at a time, %.1f ms in blocks\n",
                listingBytes / 1024, slowMillis, fastMillis);

        // The point of the change: a few block reads instead of one read per byte.  A loaded machine
        // can slow both sides down, so the ratio is what is asserted, with a floor so a machine whose
        // per-byte reads are cheap still has to be fast in absolute terms.
        if (slowMillis > 5.0)
                CHECK(fastMillis * 4.0 < slowMillis);
        CHECK(fastMillis < 50.0);

        if (archive != NULL) {
                FilenameList listed;
                archive->getFileListInDirectory(AsciiString(""), AsciiString(""), AsciiString("*"), listed, TRUE);
                CHECK_EQ(listed.size(), entries.size());

                // Every hundredth entry, read through the game's own file: the size the listing gave,
                // and the bytes at the offset it gave.
                int checked = 0, wrongSize = 0, wrongBytes = 0;
                for (size_t i = 0; i < entries.size(); i += 100) {
                        FileInfo info;
                        memset(&info, 0, sizeof(info));
                        if (!archive->getFileInfo(AsciiString(entries[i].path.c_str()), &info)) {
                                ++wrongSize;
                                continue;
                        }
                        if ((size_t)info.sizeLow != entries[i].payload.size())
                                ++wrongSize;
                        File * file = archive->openFile(entries[i].path.c_str());
                        if (file == NULL) {
                                ++wrongBytes;
                                continue;
                        }
                        const std::string got = readAll(file);
                        file->close();
                        if (got != entries[i].payload) {
                                if (++wrongBytes <= 3)
                                        printf("  %s: %zu bytes read, %zu expected\n", entries[i].path.c_str(),
                                                got.size(), entries[i].payload.size());
                        }
                        ++checked;
                }
                CHECK_EQ(checked, 80);
                CHECK_EQ(wrongSize, 0);
                CHECK_EQ(wrongBytes, 0);

                // The mount as init() does it, then the paths through the tree and the archive map.
                const long long mountStart = Clock_Ticks();
                CHECK(fs->loadBigFilesFromDirectory(AsciiString(""), AsciiString("synthetic.big"), FALSE, FALSE));
                printf("  mounting it again through the tree: %.1f ms\n", millis(Clock_Ticks() - mountStart));
                int missing = 0, found = 0;
                for (size_t i = 0; i < entries.size(); i += 250) {
                        if (fs->doesFileExist(entries[i].path.c_str()))
                                ++found;
                        else if (++missing <= 3)
                                printf("  %s: not in the tree\n", entries[i].path.c_str());
                }
                CHECK_EQ(found, 32);
                CHECK_EQ(missing, 0);
                CHECK(!fs->doesFileExist("Art\\W3D\\no_such_model.w3d"));

                FileInfo mounted;
                memset(&mounted, 0, sizeof(mounted));
                CHECK(fs->getFileInfo(AsciiString(entries[0].path.c_str()), &mounted));
                CHECK_EQ((size_t)mounted.sizeLow, entries[0].payload.size());
                File * throughMap = fs->openFile(entries[0].path.c_str());
                CHECK(throughMap != NULL);
                if (throughMap != NULL) {
                        const std::string got = readAll(throughMap);
                        throughMap->close();
                        CHECK_STR(got.c_str(), entries[0].payload.c_str());
                }
        }

        delete archive;
        delete fs;
        CHECK_EQ(chdir(previous), 0);
        removeTree(root);
}

// A download that stopped in the middle of the listing, a file that is not an archive at all, and an
// entry count no file of that size could hold: each is left out instead of parsed into garbage.
TEST(big_archives_that_are_not_archives_are_left_out)
{
        bootFileSystem();

        const std::string root = scratchRoot("test_bigindex_broken");
        removeTree(root);
        CHECK_EQ(mkdir(root.c_str(), 0755), 0);

        std::vector<Entry> entries;
        const std::string whole = buildBig(syntheticPaths(20), 8, entries);
        CHECK(writeFile(root + "/truncated.big", whole.substr(0, whole.size() / 3)));

        std::string notBig = "NOPE";
        putBe32(notBig, 64);
        putBe32(notBig, 1);
        CHECK(writeFile(root + "/notbig.big", notBig));

        // The INIZH.big that once claimed 503,382,016 files in a 40 KB file.
        std::string impossible = "BIGF";
        putBe32(impossible, 40960);
        putBe32(impossible, 503382016u);
        impossible.append(40960 - 12, '\0');
        CHECK(writeFile(root + "/impossible.big", impossible));

        // A name longer than any path, in a listing that is otherwise the right size.
        std::vector<Entry> longEntries;
        std::vector<std::string> longPath;
        longPath.push_back(std::string(9000, 'x') + ".w3d");
        const std::string longName = buildBig(longPath, 8, longEntries);
        CHECK(writeFile(root + "/longname.big", longName));

        char previous[4096];
        CHECK(getcwd(previous, sizeof(previous)) != NULL);
        CHECK_EQ(chdir(root.c_str()), 0);

        Win32BIGFileSystem * fs = NEW Win32BIGFileSystem;
        CHECK(fs->openArchiveFile("truncated.big") == NULL);
        CHECK(fs->openArchiveFile("notbig.big") == NULL);
        CHECK(fs->openArchiveFile("impossible.big") == NULL);
        CHECK(fs->openArchiveFile("longname.big") == NULL);
        delete fs;

        CHECK_EQ(chdir(previous), 0);
        removeTree(root);
}

// ArchiveFileSystem.cpp's keepRetailTextures asks FileSystem which languages EA shipped.  That is
// init()'s question and this test never runs init() - it mounts one archive by hand - so the answer
// must never be needed here.  Refusing loudly is better than a stub that answers it wrongly.
Bool FileSystem::isRetailLanguage(const char *language)
{
        fprintf(stderr, "test_bigindex: FileSystem::isRetailLanguage(%s) was reached, and this test has no stand-in for it\n",
                language != NULL ? language : "(null)");
        abort();
        return FALSE;
}
