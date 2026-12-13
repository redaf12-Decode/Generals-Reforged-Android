// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#include "GlesTraceConfig.h"

#include <SDL3/SDL.h>
#include <random>
#include <sstream>
#include <iomanip>
#include <cstring>
#include <pthread.h>

std::string GlesTrace_GenerateUUID()
{
    static std::random_device rd;
    static std::mt19937_64 gen(rd());
    static std::uniform_int_distribution<uint64_t> dist;

    uint64_t a = dist(gen);
    uint64_t b = dist(gen);

    // Set version (4) and variant bits
    a = (a & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL; // version 4
    b = (b & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL; // variant 10

    std::ostringstream oss;
    oss << std::hex << std::setfill('0')
        << std::setw(8) << (a >> 32)
        << '-'
        << std::setw(4) << ((a >> 16) & 0xFFFF)
        << '-'
        << std::setw(4) << (a & 0xFFFF)
        << '-'
        << std::setw(4) << (b >> 48)
        << '-'
        << std::setw(12) << (b & 0xFFFFFFFFFFFFULL);
    return oss.str();
}

uint64_t GlesTrace_NowNs()
{
    // Use SDL's high-resolution performance counter
    static const double frequency = (double)SDL_GetPerformanceFrequency();
    uint64_t counter = SDL_GetPerformanceCounter();
    return (uint64_t)((double)counter / frequency * 1e9);
}

uint64_t GlesTrace_ThreadIdHash()
{
    pthread_t tid = pthread_self();
    // bionic and glibc make pthread_t an integer; Darwin makes it a pointer, so neither
    // static_cast nor reinterpret_cast is valid on every target.  Copy the representation.
    uintptr_t id = 0;
    static_assert(sizeof(id) >= sizeof(tid), "pthread_t does not fit in uintptr_t");
    std::memcpy(&id, &tid, sizeof(tid));
    return id;
}