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
//  Common/ModelChecksums.h
//
//  The models and fork textures that go into the multiplayer checksum, and the cache that keeps a
//  start from reading them again (ModelChecksums.cpp).  GameEngine.cpp calls it and reports the
//  stages it fills in; nothing else in the engine needs it.
//
////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __MODELCHECKSUMS_H_
#define __MODELCHECKSUMS_H_

#include "Lib/BaseType.h"

#include <set>
#include <string>

class AsciiString;
class XferCRC;

/** The parts checksumModels is timed in.  The order is the order they run in, except MODEL_CRC_TOTAL,
        * which is all of them together; GameEngine.cpp writes one start-up line per part. */
enum ModelChecksumStage
{
        MODEL_CRC_CACHE_OPEN,                   ///< the cache file opened, and its first line read
        MODEL_CRC_CACHE_READ,                   ///< its bytes copied into memory
        MODEL_CRC_CACHE_PARSE,                  ///< those bytes turned into entries
        MODEL_CRC_MODEL_ENUMERATION,            ///< Art\W3D listed in the local roots and the archives, plus the fork textures
        MODEL_CRC_CACHE_LOOKUP,                 ///< each model's line looked up by name
        MODEL_CRC_FILE_METADATA,                ///< each model's source file asked its size and write time
        MODEL_CRC_CACHE_VALIDATION,             ///< those compared with what the line recorded
        MODEL_CRC_CRC_CALCULATION,              ///< the bytes of every model no line vouched for, read and hashed
        MODEL_CRC_CACHE_UPDATE,                 ///< this start's entries gathered for the file
        MODEL_CRC_CACHE_WRITE,                  ///< that file written and moved into place
        MODEL_CRC_TOTAL,                        ///< the whole pass
        MODEL_CRC_STAGE_COUNT
};

/** One stage's own numbers.  A stage fills in the ones that mean something for it and leaves the rest
        * zero, so a line can report every column without pretending the others were measured. */
struct ModelChecksumStageReport
{
        Real ms;                                        ///< time spent in the stage this start
        Int models;                                     ///< models the stage handled
        Int hits;                                       ///< cache lines reused, or source files whose metadata was already read
        Int misses;                                     ///< models with no line, or with no cached metadata
        Int metadataOps;                        ///< file-system calls that asked a directory or a file about itself
        Int reads;                                      ///< files opened and read
        long long bytes;                        ///< bytes read
        Int rejected;                           ///< cache lines thrown away because the file behind them changed
};

/** What one start's pass did.  It changes nothing about the checksum: every field is a count or a
        * duration, for the start-up log. */
struct ModelChecksumReport
{
        ModelChecksumReport();

        Int models;                                     ///< models and fork textures counted into the CRC
        Int read;                                       ///< models whose bytes were read this start
        Int cached;                                     ///< models whose CRC came from a cache line
        Int unreadable;                         ///< models that resolved to a file that would not open
        Int invalidated;                        ///< lines rejected because the source's size or time moved
        Int looseModels;                        ///< models a loose file answered for, rather than an archive
        Int sources;                            ///< distinct files the models were read from or checked against

        ModelChecksumStageReport stages[ MODEL_CRC_STAGE_COUNT ];

        /// A few of the rejected lines, for the log: the model and why its line was not reused.
        enum { MAX_EXAMPLES = 3, EXAMPLE_MODEL = 120, EXAMPLE_REASON = 96 };
        Int exampleCount;
        struct Example { Char model[ EXAMPLE_MODEL ]; Char reason[ EXAMPLE_REASON ]; } examples[ MAX_EXAMPLES ];
};

/** Hashes every model and fork texture into xferCRC, reading only those the cache in userDataDirectory
        * cannot vouch for.  The cache is written back (atomically, over the old one) when anything was read.
        *
        * forkTextures is FileSystem::forkTextures(), and userDataDirectory TheGlobalData's user folder;
        * both are passed in so the pass can be driven without the rest of the engine.  report may be NULL. */
void checksumModelsInto( XferCRC &xferCRC, const std::set<std::string> &forkTextures,
        const AsciiString &userDataDirectory, ModelChecksumReport *report );

/** "MODEL_CRC_CACHE_OPEN" and the like, for a stage index. */
const Char *modelChecksumStageName( Int stage );

#endif // __MODELCHECKSUMS_H_
