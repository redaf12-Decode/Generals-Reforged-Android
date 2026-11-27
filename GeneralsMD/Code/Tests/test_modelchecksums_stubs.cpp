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
 * Link-time stand-ins for test_modelchecksums, which is built from the real memory manager, strings,
 * Xfer/XferCRC, PosixLocalFileSystem and ArchiveFileSystem rather than from gameengine, as
 * test_posixlocalfilesystem and test_bigfilesystem are.  Each name here is one those sources refer
 * to and the test never reaches; reaching one stops the program and says so, rather than letting a
 * test pass over an answer that was never given.
 *
 *  - DebugInit, DebugLog: Debug.cpp does not compile off Windows yet.  DebugLog prints, so a
 *    DEBUG_LOG from the memory manager or from checksumModels is not lost.
 *  - ReleaseCrash: the memory manager stops on a corrupt block header; here that aborts.
 *  - LogicThread's flag: JobSystem::parallel_for reads it to pick the logic thread's pool, and
 *    nothing here is that thread, so the flag stays FALSE and the census is never taken.
 *  - INI: SubsystemInterfaceList::initSubsystem loads INI files; nothing here initialises a
 *    subsystem through it.
 *  - TheFileSystem, FileSystem::openFile: RAMFile::open(const char*) opens through the whole file
 *    system; the test opens files through PosixLocalFileSystem directly.
 *  - FileSystem::isRetailLanguage: ArchiveFileSystem::keepRetailTextures names it, and the test keeps
 *    no retail textures; FileSystem.cpp is not linked here.
 *  - GameDataGone: an archive read failed because its drive went away.  Every archive this test opens
 *    serves bytes from memory and stays there.
 *  - TheGameState, TheScienceStore, TheUpgradeCenter and KindOf's name list: Xfer.cpp's map-path,
 *    science, upgrade and kind-of members name them, and the checksum never transfers one.  Its
 *    member functions stop the program if one is reached, as widechar_test_stubs.cpp has them.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "Common/Debug.h"
#include "Common/FileSystem.h"
#include "Common/GameState.h"
#include "Common/INI.h"
#include "Common/KindOf.h"
#include "Common/LogicThread.h"
#include "Common/Science.h"
#include "Common/Upgrade.h"

extern "C" void DebugInit(int)
{
}

extern "C" void DebugLog(const char *format, ...)
{
        va_list args;
        va_start(args, format);
        fputs("  [DebugLog] ", stderr);
        vfprintf(stderr, format, args);
        va_end(args);
}

extern "C" void ReleaseCrash(const char *reason)
{
        fprintf(stderr, "test_modelchecksums: ReleaseCrash: %s\n", reason);
        abort();
}

static void unreachable(const char *what)
{
        fprintf(stderr, "test_modelchecksums: %s was reached, and this test has no stand-in for it\n", what);
        abort();
}

thread_local Bool LogicThread::t_isLogicThread = FALSE;
void LogicThread::noteCensus(Channel) { unreachable("LogicThread::noteCensus"); }

INI::INI() { unreachable("INI::INI"); }
INI::~INI() {}
void INI::loadDirectory(AsciiString, Bool, INILoadType, Xfer *) { unreachable("INI::loadDirectory"); }
void INI::load(AsciiString, INILoadType, Xfer *) { unreachable("INI::load"); }

FileSystem *TheFileSystem = NULL;
File *FileSystem::openFile(const Char *, Int) { unreachable("FileSystem::openFile"); return NULL; }
Bool FileSystem::isRetailLanguage(const char *) { unreachable("FileSystem::isRetailLanguage"); return FALSE; }

extern "C" void GameDataGone(const char *what)
{
        fprintf(stderr, "test_modelchecksums: GameDataGone(%s)\n", what);
        unreachable("GameDataGone");
}

GameState *TheGameState = NULL;
ScienceStore *TheScienceStore = NULL;
UpgradeCenter *TheUpgradeCenter = NULL;
AsciiString GameState::portableMapPathToRealMapPath(const AsciiString &) const
{
        unreachable("GameState::portableMapPathToRealMapPath");
        return AsciiString();
}
AsciiString GameState::realMapPathToPortableMapPath(const AsciiString &) const
{
        unreachable("GameState::realMapPathToPortableMapPath");
        return AsciiString();
}
AsciiString ScienceStore::getInternalNameForScience(ScienceType) const
{
        unreachable("ScienceStore::getInternalNameForScience");
        return AsciiString();
}
ScienceType ScienceStore::getScienceFromInternalName(const AsciiString &) const
{
        unreachable("ScienceStore::getScienceFromInternalName");
        return SCIENCE_INVALID;
}
const UpgradeTemplate *UpgradeCenter::findUpgrade(const AsciiString &) const
{
        unreachable("UpgradeCenter::findUpgrade");
        return NULL;
}
UpgradeTemplate *UpgradeCenter::firstUpgradeTemplate(void)
{
        unreachable("UpgradeCenter::firstUpgradeTemplate");
        return NULL;
}
template<> const char *KindOfMaskType::s_bitNameList[] = { NULL };
