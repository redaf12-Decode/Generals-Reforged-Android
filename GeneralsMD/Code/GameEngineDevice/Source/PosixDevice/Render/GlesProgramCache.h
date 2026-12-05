// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The program cache: what a draw's key finds without building a string.
**
** It replaces a four-entry memo searched linearly.  Four was a guess, and a scene that alternates
** five shader descriptions makes every lookup a miss: the miss then builds the text key with a dozen
** snprintf calls and looks the program up in a std::map<std::string, ...>, on every draw, for the
** rest of the frame.  A scene does exactly that - terrain, a unit, its shadow, a particle and the
** water are five descriptions in a row - so the memo was answering only the runs within one batch.
**
** What is here instead is open addressing over a growable table: the key's own hash picks a slot, the
** slot's bytes are compared exactly, and a probe walks forward until an empty slot.  Entries are
** never evicted: an entry is a program that still exists in the map behind this cache, so dropping it
** would only cost a rebuild.  A context change empties both (GlesShaders::Release_All), which is the
** one time a program must not be reused.
**
** The stored pointer is the address of a node in that map, which std::map keeps stable across
** insertions, so a hit hands back the same GlesProgram the map would have found.
*/

#pragma once

#ifndef GLESPROGRAMCACHE_H
#define GLESPROGRAMCACHE_H

#include "GlesProgramKey.h"

#include <stdlib.h>
#include <string.h>

template <typename T>
class GlesProgramCache
{
public:
        GlesProgramCache() :
                Slots(NULL),
                Capacity(0),
                Count(0),
                Lookups(0),
                Hits(0),
                Misses(0),
                Probes(0),
                Growths(0)
        {
        }

        ~GlesProgramCache() { free(Slots); }

        GlesProgramCache(const GlesProgramCache &) = delete;
        GlesProgramCache &operator=(const GlesProgramCache &) = delete;

        /// The value stored for `key`, or NULL.  Every call is counted as a hit or a miss.
        T *Find(const GlesProgramKey &key)
        {
                ++Lookups;
                if (Count != 0) {
                        const unsigned mask = Capacity - 1;
                        unsigned at = key.Hash & mask;
                        for (unsigned walked = 0; walked < Capacity; ++walked) {
                                const Slot &slot = Slots[at];
                                if (slot.Value == NULL) {
                                        break;
                                }
                                if (slot.Key == key) {
                                        ++Hits;
                                        return slot.Value;
                                }
                                ++Probes;
                                at = (at + 1) & mask;
                        }
                }
                ++Misses;
                return NULL;
        }

        /// Stores `value` under `key`.  Replacing an existing entry is allowed and keeps the count.
        void Insert(const GlesProgramKey &key, T *value)
        {
                if (value == NULL) {
                        return;
                }
                // Load factor 0.7: below it the probe chains stay short, above it the table doubles.
                if (Capacity == 0 || (Count + 1) * 10 > Capacity * 7) {
                        Grow();
                }
                if (Capacity == 0) {
                        // The table could not be allocated: the program is still in the map behind this
                        // cache, so a miss costs a lookup rather than the draw.
                        return;
                }
                Insert_Into(Slots, Capacity, key, value);
        }

        /// Empties the table.  The memory is kept: a context change is rare, a rebuild is not.
        void Clear()
        {
                Count = 0;
                if (Slots != NULL) {
                        for (unsigned at = 0; at < Capacity; ++at) {
                                Slots[at].Value = NULL;
                        }
                }
        }

        unsigned Entries() const { return Count; }
        unsigned Table_Capacity() const { return Capacity; }
        unsigned Lookup_Count() const { return Lookups; }
        unsigned Hit_Count() const { return Hits; }
        unsigned Miss_Count() const { return Misses; }
        /// Slots walked past a collision, i.e. the cost the hash did not absorb.
        unsigned Probe_Count() const { return Probes; }
        /// Times the table had to be rehashed to hold more programs.
        unsigned Growth_Count() const { return Growths; }

private:
        struct Slot
        {
                T *Value;
                GlesProgramKey Key;
        };

        void Grow()
        {
                const unsigned capacity = Capacity == 0 ? 64 : Capacity * 2;
                Slot *slots = (Slot *)calloc((size_t)capacity, sizeof(Slot));
                if (slots == NULL) {
                        return;
                }
                if (Slots != NULL) {
                        for (unsigned at = 0; at < Capacity; ++at) {
                                if (Slots[at].Value != NULL) {
                                        Insert_Into(slots, capacity, Slots[at].Key, Slots[at].Value);
                                }
                        }
                        free(Slots);
                        ++Growths;
                }
                Slots = slots;
                Capacity = capacity;
        }

        void Insert_Into(Slot *slots, unsigned capacity, const GlesProgramKey &key, T *value)
        {
                const unsigned mask = capacity - 1;
                unsigned at = key.Hash & mask;
                for (unsigned walked = 0; walked < capacity; ++walked) {
                        if (slots[at].Value == NULL) {
                                slots[at].Value = value;
                                slots[at].Key = key;
                                if (slots == Slots) {
                                        ++Count;
                                }
                                return;
                        }
                        if (slots[at].Key == key) {
                                slots[at].Value = value;
                                return;
                        }
                        at = (at + 1) & mask;
                }
        }

        Slot *Slots;
        unsigned Capacity;
        unsigned Count;
        unsigned Lookups;
        unsigned Hits;
        unsigned Misses;
        unsigned Probes;
        unsigned Growths;
};

#endif // GLESPROGRAMCACHE_H
