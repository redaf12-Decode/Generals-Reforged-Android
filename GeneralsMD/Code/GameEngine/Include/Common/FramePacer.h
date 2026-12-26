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
// Added 2026 for the Android port; see NOTICE.md and the git history.

#pragma once

#include <stddef.h>

// FramePacer.h
//
// The one frame pacer: when the next picture may start, when it is due to reach the display, and what
// the last few hundred pictures did.  Special K's frame limiter (SpecialK/src/framerate.cpp,
// widgets/frame_pacing.cpp) is the reference for the shape, reimplemented here in plain C++ on a
// monotonic clock: absolute deadlines on an exact fractional grid, an adaptive coarse sleep followed by
// a short precision phase, missed-deadline recovery that drops a backlog instead of paying it back, and
// rolling statistics that separate CPU time, presentation blocking and waiting.
//
// Nothing here knows about the engine, SDL, EGL or Vulkan, so the whole schedule can be driven by a
// virtual clock in a host test (Tests/test_frame_pacing.cpp).  The OS side - the monotonic clock, the
// absolute sleep, the pause instruction - is FramePaceClock, implemented once in FramePacer.cpp
// (FramePaceOsClock) and once in the test (VirtualClock).
//
// One authority: the engine's loop asks for the wait, and the device reports how long its present
// blocked.  A present that waited for the display tells the pacer the display is pacing this title, so
// the grid follows the display's own cadence and the engine does not add a second wait for the same
// picture - which is what a cap applied on top of VSync otherwise does.

namespace zh_frame_pace
{

/** How many delivered intervals the percentile window keeps.  256 at 60 pictures a second is four
        * seconds: long enough that one hitch does not own the p95, short enough to follow a scene. */
enum { FRAME_PACE_HISTORY = 256 };

/** A monotonic clock and the two waits the pacer needs.  Implemented for the OS and for tests. */
class FramePaceClock
{
public:
        virtual ~FramePaceClock() { }

        /** Nanoseconds on a monotonic clock.  No origin, no wrap, differences only. */
        virtual long long now_ns( void ) = 0;

        /** Sleep until the clock reads `deadline_ns`, as an absolute time.  May return early or late;
                * the pacer measures which and adapts.  Never returns before its caller asked it to. */
        virtual void sleep_until_ns( long long deadline_ns ) = 0;

        /** One iteration of the precision phase: a few hundred nanoseconds of backing off the core,
                * yielding the thread occasionally.  Must consume a little real time or the loop spins. */
        virtual void precision_wait( void ) = 0;
};

/** Something to do while the pacer is sleeping, if anything.  The engine passes its network service so
        * a socket is not held for what is left of a picture - the contract the old wait kept. */
typedef void (*FramePaceService)( void *context );

/** What the last window of pictures did.  Filled by the pacer, printed by its report. */
struct FramePaceStats
{
        int requested_fps;              ///< the picture cap this run asked for, 0 for none
        double grid_fps;                ///< what the pacer actually paces to (the display's rate, if lower)
        double refresh_hz;              ///< the display's rate when it is known, 0 when it is not

        unsigned long long frames;      ///< pictures the pacer scheduled
        unsigned long long presents;    ///< presents the device reported
        unsigned long long intervals;   ///< delivered intervals in the window and before it

        double cpu_ms;                  ///< mean time from picture start to present, block excluded
        double present_ms;              ///< mean time the present blocked (display or queue)
        double wait_ms;                 ///< mean time the pacer held the thread

        unsigned long long missed;      ///< a whole grid slot was lost and the backlog dropped
        unsigned long long late_starts; ///< the picture began after it was due to
        unsigned long long late_presents;       ///< it reached the display after its slot
        unsigned long long missed_vsyncs;       ///< a delivered interval skipped a display period
        unsigned long long display_limited;     ///< frames the display paced rather than the cap
        unsigned long long sleeps;      ///< coarse sleeps taken
        unsigned long long spins;       ///< precision iterations taken

        bool display_paced;             ///< the last present waited for the display
        bool capped_by_display;         ///< the display's rate is under the requested cap
};

class FramePacer
{
public:
        FramePacer( void );

        void set_clock( FramePaceClock *clock );
        FramePaceClock *clock( void ) const { return m_clock; }

        /** The picture cap in pictures a second, 0 for none (Picture_Rate_For's answer). */
        void set_rate( int fps );
        int rate( void ) const { return m_fps; }

        /** The display's refresh rate in Hz, 0 when nothing could tell us.  Informational: it never
                * forces a rate, it says when the display, not the cap, is what paces the title. */
        void set_display_refresh( double hz );
        double display_refresh( void ) const { return m_refresh_hz; }

        /** Forget the schedule: resume, a surface made again, a rate change, a display change.  The
                * statistics are kept - a reset is part of the run, not a new one. */
        void reset( const char *why );

        /** The device's present returned.  `blocked_ms` is how long it blocked inside the call: the
                * swap's vsync wait for GLES, the swapchain acquire's for SDL_GPU, 0 in immediate mode. */
        void note_present( double blocked_ms );

        /** The device drew but had nothing to hand to the display (no drawable, offscreen, hidden). */
        void note_no_present( void );

        /** Hold until the next picture may start, servicing `service` while it sleeps. */
        void wait_for_next_picture( FramePaceService service, void *context );

        const FramePaceStats &stats( void ) const { return m_stats; }

        /** One line for the log, at most `size` bytes.  False when the report is not asked for. */
        bool format_report( char *out, size_t size ) const;

        /** The adaptive margins, exposed for the tests that prove they adapt. */
        long long coarse_margin_ns( void ) const;
        long long spin_budget_ns( void ) const;

private:
        long long next_period_ns( void );       ///< the exact grid step, fractional remainder kept
        long long grid_step_ns( void );         ///< the step this picture's grid takes
        long long grid_step_estimate( void ) const;     ///< the same, without moving the remainder
        long long display_period_ns( void ) const;
        void align_target_to_display( long long now_ns );       ///< the next slot on the display's grid
        void wait_until( long long deadline_ns, FramePaceService service, void *context );
        void note_interval( long long ns );
        void note_pass( long long cpu_ns );
        void update_margin( long long requested_ns, long long delivered_ns );

        FramePaceClock *m_clock;
        const char *m_last_reset;               ///< why the schedule last started again, for the report
        FramePaceStats m_stats;

        int m_fps;
        long long m_period_ns;                  ///< floor of 1e9 / fps
        long long m_remainder;                  ///< the fraction carried between pictures
        double m_refresh_hz;

        bool m_active;                          ///< a grid is running
        bool m_have_grid;
        long long m_target_ns;                  ///< when the picture that starts at the next wait is due
        long long m_picture_target_ns;          ///< the same, for the picture now on screen
        long long m_picture_start_ns;
        long long m_last_present_ns;
        bool m_have_present;

        bool m_aligned;                         ///< the display paces this title: slots are whole refreshes
        bool m_primed;                          ///< one present has been measured on this schedule
        long long m_present_phase;              ///< the fraction of a refresh carried between slots

        double m_cpu_ewma_ns;                   ///< the pass without the present's block
        double m_block_ewma_ns;                 ///< how long the present blocks
        unsigned long long m_cpu_samples;       ///< passes the CPU mean was folded from
        unsigned long long m_wait_samples;      ///< waits the mean was folded from
        double m_margin_ns;                     ///< coarse sleep margin, learned from overshoot
        double m_overshoot_ewma_ns;
        long long m_spin_budget_ns;

        bool m_display_paced;

        unsigned short m_history[ FRAME_PACE_HISTORY ];
        unsigned int m_history_at;
        unsigned int m_history_count;
};

}       // namespace zh_frame_pace

/* The engine's one instance.  The loop waits through it and the devices report to it, so there is one
        pacing authority per presentation path and no second limiter. */
zh_frame_pace::FramePacer &FramePacer_Engine( void );

/** The picture cap `fps` (0 for none) and hold the thread until the next picture may start. */
void FramePacer_WaitForNextPicture( int fps, zh_frame_pace::FramePaceService service, void *context );

/** How long the present blocked inside the device's call, in milliseconds. */
void FramePacer_NotePresent( double blocked_ms );

/** The device presented nothing: no drawable, offscreen, or a hidden window. */
void FramePacer_NoteNoPresent( void );

/** The display's refresh rate in Hz, 0 when it is not known. */
void FramePacer_SetDisplayRefresh( double hz );

/** Forget the schedule after a resume, a surface change or a display change. */
void FramePacer_ResetTiming( const char *why );

/** Where the report line goes; the engine passes its DEBUG_LOG.  NULL keeps it silent. */
void FramePacer_SetLog( void (*log)( const char *line ) );

/** Whether the pacer's report was asked for (ZH_FRAME_PACING=1). */
bool FramePacer_ReportAsked( void );

/** Write a report line when its interval has passed.  Cheap: two comparisons most frames. */
void FramePacer_Tick( void );
