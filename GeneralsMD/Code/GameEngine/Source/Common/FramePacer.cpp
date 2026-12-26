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

// FramePacer.cpp
//
// The schedule, the OS clock under it, and the engine's one instance.  Ordinary C++ on purpose: the
// schedule is the part that can be wrong without a display (a grid that drifts, a backlog paid back in
// a burst, a wait that fights VSync), so Tests/test_frame_pacing.cpp drives this file with a virtual
// clock and a model of a vsync-quantised present.

#include "Common/FramePacer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <errno.h>
#include <time.h>
#endif

namespace zh_frame_pace
{

namespace
{

/* The precision phase backs off the core rather than hammering it: a yield instruction on the ARM cores
        * Android runs on, PAUSE on x86, and a thread yield every so often so the scheduler sees a thread that
        * is nearly done rather than one that is busy. */
const unsigned int kYieldEvery = 64;

/* A hard stop for the precision phase, so a clock that does not advance (a virtual one written wrong, a
        * debugger's breakpoint) cannot hang the loop.  At 60 pictures a second the phase never needs more
        * than a few hundred iterations. */
const unsigned long long kMaxSpins = 200000;

/* The coarse sleep is taken in slices no longer than this when there is a service to run, so a network
        * match's socket is serviced about as often as the old wait serviced it. */
const long long kServiceSliceNs = 2000000LL;

/* A cap of 60 and a 60 Hz panel are the same rate written two ways - 1e9/60 floored and rounded - so the
        * two are compared with this much slack before the display is called the limiter. */
const long long kPeriodToleranceNs = 1000LL;

/* A picture counts as having lost a slot when it arrived more than a slot late; the slack keeps the ns the
        * two grids disagree by (and the spin's own granularity) from reading as a lost frame. */
const long long kLateSlackNs = 500000LL;

inline void spin_hint( void )
{
#if defined(__aarch64__) || defined(__arm__)
        __asm__ __volatile__( "yield" ::: "memory" );
#elif defined(__x86_64__) || defined(__i386__)
        __asm__ __volatile__( "pause" ::: "memory" );
#endif
}

inline double mean_of( double mean, double value, unsigned long long samples )
{
        return mean + ( value - mean ) / (double)samples;
}

}       // namespace

static double env_double( const char *name, double fallback )
{
        const char *value = getenv( name );
        if ( value == NULL || value[0] == '\0' )
                return fallback;
        char *end = NULL;
        const double parsed = strtod( value, &end );
        if ( end == value || parsed < 0.0 )
                return fallback;
        return parsed;
}

/* ---------------------------------------------------------------------------------------------------
        * The OS clock: steady_clock for the reading (CLOCK_MONOTONIC on Linux and Android, QPC on Windows), an
        * absolute sleep, and the pause instruction.  The sleep is absolute on purpose - a relative nanosleep is
        * what makes a limiter drift - and it is measured by the caller, which is how the coarse margin learns
        * how late this machine wakes up. */
class FramePaceOsClock : public FramePaceClock
{
public:
        FramePaceOsClock( void ) : m_iterations( 0 )
        {
#if defined(_WIN32)
                /* Windows 10 1803 and later: a waitable timer that is not limited to the 15.6 ms
                        * scheduler tick.  An older Windows falls back to the plain one. */
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
                m_timer = CreateWaitableTimerExW( NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                        TIMER_ALL_ACCESS );
                if ( m_timer == NULL )
                        m_timer = CreateWaitableTimerW( NULL, TRUE, NULL );
#endif
        }

        ~FramePaceOsClock( void )
        {
#if defined(_WIN32)
                if ( m_timer != NULL )
                        CloseHandle( m_timer );
#endif
        }

        long long now_ns( void )
        {
                return (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch() ).count();
        }

        void sleep_until_ns( long long deadline_ns )
        {
                if ( deadline_ns <= now_ns() )
                        return;
#if defined(_WIN32)
                if ( m_timer != NULL )
                {
                        const long long remaining = deadline_ns - now_ns();
                        if ( remaining <= 0 )
                                return;
                        LARGE_INTEGER due;
                        due.QuadPart = -(LONGLONG)( remaining / 100 );      // 100 ns units, relative
                        if ( due.QuadPart == 0 )
                                due.QuadPart = -1;
                        if ( SetWaitableTimer( m_timer, &due, 0, NULL, NULL, FALSE ) )
                        {
                                WaitForSingleObject( m_timer, INFINITE );
                                return;
                        }
                }
                std::this_thread::sleep_until( std::chrono::steady_clock::time_point(
                        std::chrono::nanoseconds( deadline_ns ) ) );
#else
                struct timespec when;
                when.tv_sec = (time_t)( deadline_ns / 1000000000LL );
                when.tv_nsec = (long)( deadline_ns % 1000000000LL );
                /* CLOCK_MONOTONIC with TIMER_ABSTIME: the wake is scheduled against the clock, not against
                        * the length of the call, so a late return does not push the next one. */
                while ( clock_nanosleep( CLOCK_MONOTONIC, TIMER_ABSTIME, &when, NULL ) == EINTR )
                {
                }
#endif
        }

        void precision_wait( void )
        {
                spin_hint();
                if ( ( ++m_iterations % kYieldEvery ) == 0 )
                        std::this_thread::yield();
        }

private:
        unsigned long long m_iterations;
#if defined(_WIN32)
        HANDLE m_timer;
#endif
};

FramePacer::FramePacer( void )
        : m_clock( NULL ), m_last_reset( "start" ), m_fps( 0 ), m_period_ns( 0 ), m_remainder( 0 ), m_refresh_hz( 0.0 ),
          m_active( false ), m_have_grid( false ), m_target_ns( 0 ), m_picture_target_ns( 0 ),
          m_picture_start_ns( 0 ), m_last_present_ns( 0 ), m_have_present( false ), m_aligned( false ),
          m_primed( false ), m_present_phase( 0 ), m_cpu_ewma_ns( 0.0 ), m_block_ewma_ns( 0.0 ),
          m_cpu_samples( 0 ), m_wait_samples( 0 ), m_margin_ns( 120.0e3 ),     // the floor, so the first wait already sleeps
          m_overshoot_ewma_ns( 0.0 ),
          m_spin_budget_ns( (long long)( env_double( "ZH_FRAME_PACING_SPIN_US", 2000.0 ) * 1000.0 ) ),
          m_display_paced( false ), m_history_at( 0 ), m_history_count( 0 )
{
        memset( &m_stats, 0, sizeof( m_stats ) );
        memset( m_history, 0, sizeof( m_history ) );
}

void FramePacer::set_clock( FramePaceClock *clock )
{
        m_clock = clock;
        reset( "the clock" );
}

void FramePacer::set_rate( int fps )
{
        if ( fps == m_fps )
                return;
        m_fps = fps;
        m_stats.requested_fps = fps;
        m_period_ns = fps > 0 ? 1000000000LL / (long long)fps : 0;
        m_remainder = 0;
        /* A rate picked in the Options page reaches here mid-match.  Keeping the old grid would make the
                * next picture wait out the *previous* rate's interval - a 30 to 60 change held the first fast
                * picture for a whole 33 ms - so the grid starts again from this picture. */
        reset( "the rate changed" );
}

void FramePacer::set_display_refresh( double hz )
{
        if ( hz < 0.0 )
                hz = 0.0;
        m_refresh_hz = hz;
        m_stats.refresh_hz = hz;
}

void FramePacer::reset( const char *why )
{
        m_last_reset = why != NULL ? why : "start";
        m_active = false;
        m_have_grid = false;
        m_target_ns = 0;
        m_picture_target_ns = 0;
        m_picture_start_ns = 0;
        m_last_present_ns = 0;
        m_have_present = false;
        m_display_paced = false;
        m_aligned = false;
        m_primed = false;
        m_present_phase = 0;
        m_stats.display_paced = false;
        m_stats.capped_by_display = false;
}

long long FramePacer::next_period_ns( void )
{
        if ( m_fps <= 0 )
                return 0;
        /* The exact step, fraction kept: 1e9 / 60 is 16666666.67 ns, and taking the floor every picture
                * loses 0.4 ns a picture, 144 us an hour.  The remainder carried from picture to picture makes
                * the sum of N steps exactly 1e9 * N / fps, so the grid never drifts. */
        m_remainder += 1000000000LL;
        const long long period = m_remainder / (long long)m_fps;
        m_remainder -= period * (long long)m_fps;
        return period;
}

long long FramePacer::display_period_ns( void ) const
{
        return m_refresh_hz > 0.5 ? (long long)( 1000000000.0 / m_refresh_hz + 0.5 ) : 0;
}

long long FramePacer::grid_step_ns( void )
{
        long long step = next_period_ns();
        const long long refreshPeriod = display_period_ns();
        /* When the display is what paced the last present, a cap above its rate cannot be met.  Pacing to
                * the display's own period keeps the grid reachable and stops the limiter asking for a slot that
                * does not exist: a 240 row on a 60 Hz panel presents at 60, and the report says so. */
        if ( m_display_paced && refreshPeriod > 0 && step + kPeriodToleranceNs < refreshPeriod )
                step = refreshPeriod;
        return step;
}

long long FramePacer::grid_step_estimate( void ) const
{
        const long long refreshPeriod = display_period_ns();
        if ( ( m_display_paced || m_aligned ) && refreshPeriod > 0
                        && m_period_ns + kPeriodToleranceNs < refreshPeriod )
                return refreshPeriod;
        return m_period_ns;
}

void FramePacer::note_pass( long long cpu_ns )
{
        if ( cpu_ns < 0 )
                cpu_ns = 0;
        /* Clamped so one horrible pass (a map load, a level start) does not move the next pictures' start
                * time by more than three quarters of a picture for dozens of frames. */
        const double cap = m_period_ns > 0 ? (double)m_period_ns * 0.75 : 8.0e6;
        const double value = (double)cpu_ns > cap ? cap : (double)cpu_ns;
        m_cpu_ewma_ns = m_cpu_ewma_ns <= 0.0 ? value : m_cpu_ewma_ns * 0.8 + value * 0.2;
        ++m_cpu_samples;
        m_stats.cpu_ms = mean_of( m_stats.cpu_ms, (double)cpu_ns / 1.0e6, m_cpu_samples );
}

void FramePacer::note_interval( long long ns )
{
        if ( ns <= 0 )
                return;
        const double micros = (double)ns / 1000.0;
        m_history[ m_history_at ] = (unsigned short)( micros > 65535.0 ? 65535 : micros );
        m_history_at = ( m_history_at + 1 ) % FRAME_PACE_HISTORY;
        if ( m_history_count < FRAME_PACE_HISTORY )
                ++m_history_count;
        ++m_stats.intervals;

        /* A delivery that took one and a half slots or more: the slot the pacer planned did not happen.
                * Measured against the grid, not the panel - 60 on a 90 Hz panel alternates one and two refreshes
                * by design, and that is not a missed slot. */
        if ( ns > grid_step_estimate() * 3 / 2 )
                ++m_stats.missed_vsyncs;
}

void FramePacer::note_present( double blocked_ms )
{
        if ( m_clock == NULL )
                return;
        const long long now = m_clock->now_ns();
        long long blocked = (long long)( blocked_ms * 1.0e6 );
        if ( blocked < 0 )
                blocked = 0;

        ++m_stats.presents;
        m_stats.present_ms = mean_of( m_stats.present_ms, (double)blocked / 1.0e6, m_stats.presents );
        m_block_ewma_ns = m_block_ewma_ns <= 0.0 ? (double)blocked : m_block_ewma_ns * 0.8 + (double)blocked * 0.2;

        if ( m_picture_start_ns > 0 )
                note_pass( now - m_picture_start_ns - blocked );

        /* Did this present wait for the display?  Half a picture or half a refresh, whichever is shorter:
                * a present that waited that long was waiting for a vblank, and from then on the display, not the
                * cap, decides where a slot can be. */
        const long long refreshPeriod = display_period_ns();
        const long long half = m_period_ns > 0 && refreshPeriod > 0
                ? std::min( m_period_ns, refreshPeriod ) / 2
                : ( m_period_ns > 0 ? m_period_ns / 2 : refreshPeriod / 2 );
        m_display_paced = blocked > 0 && half > 0 && blocked >= half;

        /* Only pictures the pacer scheduled count as deliveries: the graphics probe and the loading
                * screens present too, and their intervals are not what this run is measuring. */
        if ( m_have_present && m_active && m_have_grid )
                note_interval( now - m_last_present_ns );
        m_last_present_ns = now;
        m_have_present = true;

        if ( m_display_paced && m_period_ns > 0 && m_period_ns + kPeriodToleranceNs < refreshPeriod )
        {
                ++m_stats.display_limited;
                m_stats.capped_by_display = true;
        }
        if ( m_display_paced )
                m_aligned = true;
        m_stats.display_paced = m_aligned;

        if ( !m_active || !m_have_grid || m_period_ns <= 0 || m_picture_target_ns <= 0 )
        {
                m_primed = true;
                return;
        }
        if ( !m_primed )
        {
                /* The first picture of a schedule is measured but not judged - its pass length was unknown
                        * when its slot was placed, so it is late by construction.  Its slot still has to be moved
                        * onto where the picture actually landed, or the whole schedule inherits the error. */
                m_primed = true;
                if ( m_aligned )
                        align_target_to_display( now );
                else
                        m_target_ns = now + grid_step_ns();
                return;
        }

        if ( m_aligned )
        {
                const long long late = now - m_picture_target_ns;
                if ( late > m_period_ns + kLateSlackNs )
                        ++m_stats.missed;
                else if ( late > m_period_ns / 2 )
                        ++m_stats.late_presents;
                align_target_to_display( now );
                return;
        }

        /* Where this picture landed against the slot it was planned for.  Half a picture is the
                * tolerance: a present quantised to the display's vblank lands within one of those, and chasing
                * that would fight the display.  Anything later than half a picture is a slot that did not
                * happen, and the grid is moved onto the present that did - otherwise the grid would march on
                * unreachable and every picture after it would be late for the rest of the session. */
        const long long late = now - m_picture_target_ns;
        if ( late > m_period_ns / 2 )
        {
                ++m_stats.late_presents;
                if ( late > m_period_ns + kLateSlackNs )
                        ++m_stats.missed;
                m_target_ns = now + grid_step_ns();
        }
}

void FramePacer::align_target_to_display( long long now_ns )
{
        const long long refreshPeriod = display_period_ns();
        long long step = m_period_ns;
        if ( refreshPeriod > 0 && step < refreshPeriod )
                step = refreshPeriod;   // a cap above the panel cannot be met; the panel is the grid
        if ( refreshPeriod <= 0 || step <= 0 )
        {
                m_target_ns = now_ns + step;
                return;
        }
        /* Whole refreshes only: a picture can reach glass on a vblank and nowhere else.  When the cap is not a
                * multiple of the refresh - 60 on a 90 Hz panel is one and a half - the fraction is carried, so the
                * slots go two refreshes, one, two, one... and average exactly the requested rate instead of
                * locking to half of it. */
        m_present_phase += step;
        long long vblanks = ( m_present_phase + refreshPeriod / 2 ) / refreshPeriod;
        if ( vblanks < 1 )
                vblanks = 1;
        m_present_phase -= vblanks * refreshPeriod;
        m_target_ns = now_ns + vblanks * refreshPeriod;
}

void FramePacer::note_no_present( void )
{
        if ( m_clock == NULL )
                return;
        /* Nothing reached the display, so nothing paced this picture: the whole pass was CPU. */
        m_display_paced = false;
        m_stats.display_paced = false;
        if ( m_picture_start_ns > 0 )
                note_pass( m_clock->now_ns() - m_picture_start_ns );
}

void FramePacer::update_margin( long long requested_ns, long long delivered_ns )
{
        const double overshoot = (double)( delivered_ns - requested_ns );
        m_overshoot_ewma_ns = m_overshoot_ewma_ns == 0.0 ? overshoot
                : m_overshoot_ewma_ns * 0.7 + overshoot * 0.3;
        /* One and a half times the overshoot this machine keeps showing, plus a floor for the timer
                * granularity hiding under it: the coarse sleep ends that much before the deadline, and the
                * precision phase covers the rest.  Bounded by a quarter of a picture, so a loaded device sleeps
                * in chunks rather than spinning a whole picture - a spin is only ever the last stretch. */
        double margin = m_overshoot_ewma_ns * 1.5 + 120.0e3;
        const double most = m_period_ns > 0 ? (double)m_period_ns * 0.25 : 3.0e6;
        if ( margin < 120.0e3 )
                margin = 120.0e3;
        if ( margin > most )
                margin = most;
        /* The spin that covers this margin is the part that costs battery, so it has a ceiling of its own
                * (ZH_FRAME_PACING_SPIN_US).  It is set above what a phone's sleeps jitter by, because a margin
                * under that jitter is a picture that lands late: the ceiling is a guard against a pathological
                * device, not a normal operating point. */
        if ( m_spin_budget_ns > 0 && margin > (double)m_spin_budget_ns )
                margin = (double)m_spin_budget_ns;
        m_margin_ns = margin;
}

long long FramePacer::coarse_margin_ns( void ) const
{
        return (long long)m_margin_ns;
}

long long FramePacer::spin_budget_ns( void ) const
{
        return m_spin_budget_ns;
}

void FramePacer::wait_until( long long deadline_ns, FramePaceService service, void *context )
{
        const long long waitedFrom = m_clock->now_ns();
        unsigned long long spins = 0;
        for ( ;; )
        {
                const long long now = m_clock->now_ns();
                const long long remaining = deadline_ns - now;
                if ( remaining <= 0 )
                        break;

                /* Sleep while there is more left than the last stretch, and never sleep across the
                        * deadline: the coarse sleep ends `margin` early, and the precision phase - the spin that
                        * costs battery - only ever covers that margin. */
                const long long margin = (long long)m_margin_ns;
                if ( remaining > margin )
                {
                        long long sleepTo = deadline_ns - margin;
                        if ( service != NULL && sleepTo - now > kServiceSliceNs )
                                sleepTo = now + kServiceSliceNs;
                        m_clock->sleep_until_ns( sleepTo );
                        const long long delivered = m_clock->now_ns();
                        update_margin( sleepTo, delivered );
                        ++m_stats.sleeps;
                        if ( service != NULL )
                                service( context );
                        continue;
                }

                if ( spins >= kMaxSpins )
                        break;          // the clock is not advancing; the picture starts now
                m_clock->precision_wait();
                ++m_stats.spins;
                ++spins;
        }
        const double waited = (double)( m_clock->now_ns() - waitedFrom ) / 1.0e6;
        ++m_wait_samples;
        m_stats.wait_ms = mean_of( m_stats.wait_ms, waited, m_wait_samples );
}

void FramePacer::wait_for_next_picture( FramePaceService service, void *context )
{
        if ( m_clock == NULL )
                return;

        const long long now = m_clock->now_ns();
        if ( m_fps <= 0 || m_period_ns <= 0 )
        {
                /* Uncapped: no grid at all, so -noFPSLimit and a fast replay keep every pass they can get. */
                m_active = false;
                m_have_grid = false;
                m_picture_start_ns = 0;
                return;
        }

        if ( !m_active )
        {
                m_active = true;
                m_have_present = false;
                m_have_grid = false;
        }
        if ( !m_have_grid )
        {
                m_target_ns = now + next_period_ns();
                m_have_grid = true;
        }

        /* The picture is due on the grid and the pass takes about as long as the last few did, so its
                * sleep ends that much before the due time and the draw lands on it.  Without this the draw
                * starts on the deadline, reaches the display a pass late, and every picture is one refresh
                * behind for no reason - the latency a limiter is blamed for. */
        m_picture_target_ns = m_target_ns;
        const long long cpu = m_cpu_ewma_ns > 0.0 ? (long long)m_cpu_ewma_ns : 0;
        wait_until( m_target_ns - cpu, service, context );

        const long long start = m_clock->now_ns();
        if ( start - m_picture_target_ns > m_period_ns / 2 )
                ++m_stats.late_starts;
        m_picture_start_ns = start;
        ++m_stats.frames;

        /* The next slot, on the exact grid.  If this picture began more than a whole picture behind it, the
                * grid is not reachable any more: drop the backlog rather than pay it back as a burst of
                * zero-wait pictures, which is what a stutter looks like from the inside.  When the display is
                * what paces the title, this provisional slot is replaced by the present's own measurement. */
        if ( !m_aligned )
        {
                m_target_ns += grid_step_ns();
                if ( start - m_target_ns > m_period_ns )
                {
                        ++m_stats.missed;
                        m_target_ns = start + grid_step_ns();
                }
        }
        m_stats.grid_fps = 1.0e9 / (double)grid_step_estimate();
}

bool FramePacer::format_report( char *out, size_t size ) const
{
        if ( out == NULL || size == 0 )
                return false;
        if ( m_stats.intervals == 0 )
        {
                snprintf( out, size, "FRAME PACING: cap %d, no picture delivered yet", m_stats.requested_fps );
                return true;
        }

        unsigned short window[ FRAME_PACE_HISTORY ];
        const unsigned int count = m_history_count;
        memcpy( window, m_history, sizeof( unsigned short ) * count );
        std::sort( window, window + count );
        double sum = 0.0;
        for ( unsigned int i = 0; i < count; ++i )
                sum += window[ i ];
        const double mean = count > 0 ? sum / (double)count : 0.0;
        double variance = 0.0;
        for ( unsigned int i = 0; i < count; ++i )
        {
                const double delta = window[ i ] - mean;
                variance += delta * delta;
        }
        variance = count > 1 ? variance / (double)( count - 1 ) : 0.0;

        const unsigned int p50 = count > 0 ? window[ count / 2 ] : 0;
        const unsigned int p95 = count > 0 ? window[ std::min( count - 1, (unsigned int)( count * 0.95 ) ) ] : 0;
        const unsigned int p99 = count > 0 ? window[ std::min( count - 1, (unsigned int)( count * 0.99 ) ) ] : 0;
        const unsigned int worst = count > 0 ? window[ count - 1 ] : 0;

        snprintf( out, size,
                "FRAME PACING: cap %d grid %.2f display %.2f Hz%s | delivered %.2f fps mean %.3f "
                "p50 %.3f p95 %.3f p99 %.3f worst %.3f var %.4f ms2 | cpu %.3f present %.3f wait %.3f | "
                "sleeps %llu spins %llu | late start %llu late present %llu missed %llu vsync %llu | reset: %s%s\n",
                m_stats.requested_fps,
                m_stats.grid_fps,
                m_stats.refresh_hz,
                m_stats.capped_by_display ? " (display-limited)" : "",
                mean > 0.0 ? 1.0e6 / mean : 0.0,
                mean / 1000.0, p50 / 1000.0, p95 / 1000.0, p99 / 1000.0, worst / 1000.0, variance / 1.0e6,
                m_stats.cpu_ms, m_stats.present_ms, m_stats.wait_ms,
                m_stats.sleeps, m_stats.spins,
                m_stats.late_starts, m_stats.late_presents, m_stats.missed, m_stats.missed_vsyncs,
                m_last_reset,
                m_stats.display_paced ? " (display-paced)" : "" );
        return true;
}

}       // namespace zh_frame_pace

/* ---------------------------------------------------------------------------------------------------
        * The engine's instance and the hooks the devices and the loop use. */

namespace
{

zh_frame_pace::FramePaceOsClock &os_clock( void )
{
        static zh_frame_pace::FramePaceOsClock clock;
        return clock;
}

void (*s_log)( const char *line ) = NULL;
bool s_reportAsked = false;
bool s_reportAskedKnown = false;
long long s_nextReportNs = 0;
long long s_reportIntervalNs = 0;

}       // namespace

zh_frame_pace::FramePacer &FramePacer_Engine( void )
{
        static zh_frame_pace::FramePacer pacer;
        if ( pacer.clock() == NULL )
                pacer.set_clock( &os_clock() );
        return pacer;
}

void FramePacer_WaitForNextPicture( int fps, zh_frame_pace::FramePaceService service, void *context )
{
        zh_frame_pace::FramePacer &pacer = FramePacer_Engine();
        pacer.set_rate( fps );
        pacer.wait_for_next_picture( service, context );
}

void FramePacer_NotePresent( double blocked_ms )
{
        FramePacer_Engine().note_present( blocked_ms );
}

void FramePacer_NoteNoPresent( void )
{
        FramePacer_Engine().note_no_present();
}

void FramePacer_SetDisplayRefresh( double hz )
{
        FramePacer_Engine().set_display_refresh( hz );
}

void FramePacer_ResetTiming( const char *why )
{
        FramePacer_Engine().reset( why );
}

void FramePacer_SetLog( void (*log)( const char *line ) )
{
        s_log = log;
}

bool FramePacer_ReportAsked( void )
{
        if ( !s_reportAskedKnown )
        {
                s_reportAskedKnown = true;
                const char *asked = getenv( "ZH_FRAME_PACING" );
                s_reportAsked = asked != NULL && asked[0] != '\0' && strcmp( asked, "0" ) != 0;
        }
        return s_reportAsked;
}

void FramePacer_Tick( void )
{
        if ( !FramePacer_ReportAsked() || s_log == NULL )
                return;
        zh_frame_pace::FramePacer &pacer = FramePacer_Engine();
        if ( pacer.clock() == NULL )
                return;
        const long long now = pacer.clock()->now_ns();
        if ( s_reportIntervalNs == 0 )
        {
                const double ms = zh_frame_pace::env_double( "ZH_FRAME_PACING_INTERVAL_MS", 5000.0 );
                s_reportIntervalNs = (long long)( ( ms > 100.0 ? ms : 5000.0 ) * 1.0e6 );
        }
        const long long interval = s_reportIntervalNs;
        if ( s_nextReportNs == 0 )
        {
                s_nextReportNs = now + interval;
                return;
        }
        if ( now < s_nextReportNs )
                return;
        s_nextReportNs = now + interval;
        char line[ 640 ];
        if ( pacer.format_report( line, sizeof( line ) ) )
                s_log( line );
}
