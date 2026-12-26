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
/*
 * Common/FramePacer.h - the pacing schedule, driven by a clock that is not the machine's.
 *
 * Why a virtual clock instead of a benchmark: what a pacer can get wrong is not "is it fast" but "does
 * the deadline drift", "is a backlog paid back in a burst", "does a rate change inherit the old grid",
 * "does the engine wait on top of VSync".  None of those needs a display, and all of them are invisible
 * in a frame-rate counter.  Each case below is one of them, with a model of the display: a pass of a
 * known length, and a present that returns at the next vblank (VSync) or at once (immediate mode).
 *
 * The numbers are the real catalogue's rows (60, 30) and the panels a phone actually has (60, 90, 120),
 * plus 144 and 240 for the desktop grid.
 */
#include "test_harness.h"
#include "Common/FramePacer.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

/* A clock that only moves when it is asked to, and comes back from a sleep `overshoot_ns` late - which
        * is what a real one does (Linux's timer slack alone is tens of microseconds).  The pacer has to be
        * accurate in spite of that, which is what the coarse margin and the precision phase are for. */
struct VirtualClock : zh_frame_pace::FramePaceClock
{
        long long t;
        long long overshoot_ns;
        long long spin_step_ns;
        unsigned long long sleeps;
        unsigned long long spins;

        VirtualClock( void )
                : t( 0 ), overshoot_ns( 60000 ), spin_step_ns( 100 ), sleeps( 0 ), spins( 0 )
        {
        }

        long long now_ns( void ) { return t; }

        void sleep_until_ns( long long deadline_ns )
        {
                ++sleeps;
                if ( deadline_ns > t )
                        t = deadline_ns;
                t += overshoot_ns;
        }

        void precision_wait( void )
        {
                ++spins;
                t += spin_step_ns;
        }
};

/* A run of pictures: the pacer's wait, the pass, and the present that ends it.  `refresh_hz` of 0 is a
        * display that never blocks (immediate mode, or no drawable): the present returns at once. */
struct Rig
{
        VirtualClock clock;
        zh_frame_pace::FramePacer pacer;
        double refresh_hz;
        long long cpu_ns;
        double blocked_total_ms;

        std::vector<long long> present_ns;      ///< when each picture reached the display
        std::vector<long long> interval_ns;     ///< present to present, the eye's interval
        std::vector<double> blocked_ms;         ///< how long each present blocked

        Rig( int fps, double refresh, double cpu_ms )
                : refresh_hz( refresh ), cpu_ns( (long long)( cpu_ms * 1.0e6 ) ), blocked_total_ms( 0.0 )
        {
                pacer.set_clock( &clock );
                pacer.set_display_refresh( refresh );
                pacer.set_rate( fps );
        }

        void frame( void )
        {
                pacer.wait_for_next_picture( NULL, NULL );
                clock.t += cpu_ns;
                long long blocked = 0;
                if ( refresh_hz > 0.5 )
                {
                        const long long vblank = (long long)( 1.0e9 / refresh_hz + 0.5 );
                        const long long end = ( ( clock.t + vblank - 1 ) / vblank ) * vblank;
                        blocked = end - clock.t;
                        clock.t = end;
                }
                const double blocked_ms_this = (double)blocked / 1.0e6;
                blocked_ms.push_back( blocked_ms_this );
                blocked_total_ms += blocked_ms_this;
                pacer.note_present( blocked_ms_this );

                if ( !present_ns.empty() )
                        interval_ns.push_back( clock.t - present_ns.back() );
                present_ns.push_back( clock.t );
        }

        void frames( int count )
        {
                for ( int i = 0; i < count; ++i )
                        frame();
        }

        /* Measured here, not read from the pacer: a pacer that reports its own interval is not evidence. */
        double mean_ms( size_t from = 0 ) const
        {
                double sum = 0.0;
                for ( size_t i = from; i < interval_ns.size(); ++i )
                        sum += (double)interval_ns[ i ];
                return interval_ns.size() <= from ? 0.0 : sum / (double)( interval_ns.size() - from ) / 1.0e6;
        }

        double percentile_ms( double fraction, size_t from = 0 ) const
        {
                if ( interval_ns.size() <= from )
                        return 0.0;
                std::vector<long long> sorted( interval_ns.begin() + from, interval_ns.end() );
                std::sort( sorted.begin(), sorted.end() );
                size_t at = (size_t)( (double)sorted.size() * fraction );
                if ( at >= sorted.size() )
                        at = sorted.size() - 1;
                return (double)sorted[ at ] / 1.0e6;
        }

        double min_ms( void ) const
        {
                return interval_ns.empty() ? 0.0 : (double)*std::min_element( interval_ns.begin(), interval_ns.end() ) / 1.0e6;
        }

        double max_ms( void ) const
        {
                return interval_ns.empty() ? 0.0 : (double)*std::max_element( interval_ns.begin(), interval_ns.end() ) / 1.0e6;
        }

        double variance_ms2( size_t from = 0 ) const
        {
                const double mean = mean_ms( from );
                double sum = 0.0;
                for ( size_t i = from; i < interval_ns.size(); ++i )
                {
                        const double delta = (double)interval_ns[ i ] / 1.0e6 - mean;
                        sum += delta * delta;
                }
                return interval_ns.size() > from + 1 ? sum / (double)( interval_ns.size() - from - 1 ) : 0.0;
        }
};

const double MS_30 = 1000.0 / 30.0;
const double MS_60 = 1000.0 / 60.0;

}       // namespace

TEST(frame_pacing_60_on_a_60_hz_panel)
{
        Rig rig( 60, 60.0, 5.0 );
        rig.frames( 600 );

        /* The whole point: every picture is one panel period from the last, not "about 60 a second". */
        CHECK_NEAR( rig.mean_ms(), MS_60, 0.01 );
        CHECK_NEAR( rig.percentile_ms( 0.50 ), MS_60, 0.05 );
        CHECK_NEAR( rig.percentile_ms( 0.99 ), MS_60, 0.20 );
        CHECK( rig.variance_ms2( 2 ) < 0.01 );
        CHECK( rig.pacer.stats().missed == 0 );
        CHECK( rig.pacer.stats().late_presents == 0 );

        /* One authority: the wait and the present together are one period, never two.  A limiter stacked on
           a blocking VSync would show a period of ~33 ms here, which is what a "60 fps cap" felt like on
           GLES before the pacer knew the present blocked. */
        const double wait_ms = rig.pacer.stats().wait_ms;
        CHECK( wait_ms + rig.blocked_total_ms / (double)rig.present_ns.size() < MS_60 * 1.05 );
        CHECK_NEAR( wait_ms + rig.blocked_total_ms / (double)rig.present_ns.size() + 5.0, MS_60, MS_60 * 0.10 );
}

TEST(frame_pacing_30_on_a_60_hz_panel)
{
        Rig rig( 30, 60.0, 5.0 );
        rig.frames( 400 );

        /* Two panel periods a picture, every picture.  The grid that stepped by a truncated period and was
           never rebased onto the display delivered 8 pictures of 398 after one refresh instead of two (a
           model of the old wait, 5 ms pass); the tails here prove every picture gets its two. */
        CHECK_NEAR( rig.mean_ms(), MS_30, 0.02 );
        CHECK_NEAR( rig.percentile_ms( 0.01 ), MS_30, 1.0 );
        CHECK_NEAR( rig.percentile_ms( 0.99 ), MS_30, 1.0 );
        CHECK( rig.min_ms() >= MS_30 - 0.5 );           // not one picture a refresh early, ever
        CHECK( rig.variance_ms2( 2 ) < 0.10 );
        CHECK( rig.pacer.stats().missed == 0 );
}

TEST(frame_pacing_60_on_a_90_hz_panel)
{
        Rig rig( 60, 90.0, 5.0 );
        rig.frames( 600 );

        /* 60 does not divide 90, so the pictures alternate one and two panel periods - 11.1 and 22.2 ms -
           and that alternation is the display's, not the pacer's: the average is the requested rate and the
           worst case is one extra refresh.  A pacer that stepped by a fixed 16.67 ms here slid off the vblank
           grid and locked to 45 fps (every picture two refreshes), which is what this checks against. */
        CHECK_NEAR( rig.mean_ms(), MS_60, 0.05 );
        CHECK_NEAR( rig.percentile_ms( 0.01 ), 1000.0 / 90.0, 0.05 );
        CHECK( rig.percentile_ms( 0.99 ) <= 1000.0 / 90.0 * 2.0 + 0.5 );
        CHECK( rig.pacer.stats().missed == 0 );
        CHECK( rig.pacer.stats().missed_vsyncs == 0 );
}

TEST(frame_pacing_60_on_a_120_hz_panel)
{
        Rig rig( 60, 120.0, 5.0 );
        rig.frames( 600 );

        CHECK_NEAR( rig.mean_ms(), MS_60, 0.02 );
        CHECK_NEAR( rig.percentile_ms( 0.99 ), MS_60, 0.30 );
        CHECK( rig.variance_ms2( 2 ) < 0.05 );
        CHECK( rig.pacer.stats().missed == 0 );
}

TEST(frame_pacing_keeps_the_fractional_clock_tick)
{
        /* Immediate mode: the grid is the only thing pacing, so the delivered interval is the pacer's own
           arithmetic.  1e9 / 144 is 6944444.44 ns; taking the floor every picture loses half a nanosecond, and a
           naive `deadline += 1e9 / fps` is 4.8 ms behind after an hour.  Over 100k pictures the sum of the
           steps must still be the exact 1e9 * N / 144. */
        Rig rig( 144, 0.0, 2.0 );
        rig.frames( 100000 );

        const double expected = (double)rig.interval_ns.size() * 1.0e9 / 144.0;
        double delivered = 0.0;
        for ( size_t i = 0; i < rig.interval_ns.size(); ++i )
                delivered += (double)rig.interval_ns[ i ];
        /* Within a microsecond over 694 seconds: no drift. */
        CHECK_NEAR( delivered, expected, 1000.0 );
        CHECK_NEAR( rig.mean_ms(), 1000.0 / 144.0, 0.001 );
}

TEST(frame_pacing_does_not_drift_over_a_long_session)
{
        Rig rig( 60, 60.0, 5.0 );
        rig.frames( 20000 );

        /* The first thousand pictures and the last thousand are paced the same: nothing accumulates. */
        const double early = rig.percentile_ms( 0.50, 0 );
        const double late = rig.percentile_ms( 0.50, rig.interval_ns.size() - 1000 );
        CHECK_NEAR( late, early, 0.05 );
        CHECK_NEAR( late, MS_60, 0.05 );
        CHECK( rig.pacer.stats().missed == 0 );
}

TEST(frame_pacing_recovers_from_a_missed_deadline)
{
        Rig rig( 60, 60.0, 5.0 );
        rig.frames( 120 );

        /* A pass that overruns by more than a picture - a texture upload, a level start, an OS pre-emption. */
        const size_t before = rig.interval_ns.size();
        rig.pacer.wait_for_next_picture( NULL, NULL );
        rig.clock.t += 40000000LL;              // a 40 ms pass
        rig.clock.t = ( ( rig.clock.t + 16666666 ) / 16666667 ) * 16666667;
        rig.pacer.note_present( 0.0 );
        rig.present_ns.push_back( rig.clock.t );

        /* The backlog is dropped, not paid back: the next pictures are paced normally, with no burst of
           zero-wait pictures and no pause longer than one picture. */
        rig.frames( 60 );
        CHECK( rig.pacer.stats().missed >= 1 );
        CHECK( rig.pacer.stats().missed <= 2 );
        const double after_min = rig.min_ms();
        const double after_max = rig.max_ms();
        CHECK( after_min >= MS_60 * 0.9 );
        CHECK( after_max <= MS_60 * 1.25 );
        CHECK_NEAR( rig.mean_ms(), MS_60, 0.05 );

        /* And the statistics say a slot was lost rather than silently swallowing it. */
        CHECK( rig.interval_ns.size() > before );
        CHECK( rig.pacer.stats().missed_vsyncs >= 1 );
}

TEST(frame_pacing_follows_a_rate_change)
{
        Rig rig( 60, 60.0, 5.0 );
        rig.frames( 120 );

        rig.pacer.set_rate( 30 );
        const size_t at30 = rig.interval_ns.size();
        rig.frames( 60 );
        /* The first picture after the change is paced at the new rate, not the old one. */
        CHECK_NEAR( (double)rig.interval_ns[ at30 ] / 1.0e6, MS_30, 1.0 );
        CHECK_NEAR( (double)rig.interval_ns[ at30 + 1 ] / 1.0e6, MS_30, 1.0 );
        CHECK_NEAR( rig.mean_ms( at30 ), MS_30, 0.02 );

        rig.pacer.set_rate( 60 );
        const size_t at60 = rig.interval_ns.size();
        rig.frames( 60 );
        /* And the other way: no stale 33 ms deadline holding the first fast picture. */
        CHECK_NEAR( (double)rig.interval_ns[ at60 ] / 1.0e6, MS_60, 1.0 );
        CHECK_NEAR( (double)rig.interval_ns[ at60 + 1 ] / 1.0e6, MS_60, 1.0 );
        CHECK_NEAR( rig.mean_ms( at60 ), MS_60, 0.02 );
        CHECK_EQ( rig.pacer.rate(), 60 );
}

TEST(frame_pacing_forgets_the_deadline_across_a_pause)
{
        Rig rig( 60, 60.0, 5.0 );
        rig.frames( 60 );

        /* Five minutes in the background: Android's surface came back, the process was frozen, whatever.
           Nothing of the old grid may survive - neither a deadline in the past (a burst) nor one far ahead
           (a pause). */
        rig.pacer.reset( "the app was in the background" );
        rig.clock.t += 300000000000LL;

        const size_t resume = rig.interval_ns.size();
        rig.frames( 30 );
        CHECK_NEAR( (double)rig.interval_ns[ resume + 1 ] / 1.0e6, MS_60, 1.0 );
        CHECK_NEAR( rig.mean_ms( resume + 1 ), MS_60, 0.02 );
        CHECK( rig.min_ms() >= MS_60 * 0.9 );
}

TEST(frame_pacing_uncapped_never_waits)
{
        Rig rig( 0, 60.0, 5.0 );
        rig.frames( 100 );

        /* -noFPSLimit, -turbo, -headless, a fast replay: every pass the machine can make, and no wait, no
           sleep and no spin at all.  A pacer that "helps" here would steal the passes a benchmark asked for. */
        CHECK_EQ( rig.clock.sleeps, 0ULL );
        CHECK_EQ( rig.clock.spins, 0ULL );
        CHECK_NEAR( rig.mean_ms(), 1000.0 / 60.0, 0.5 );
}

TEST(frame_pacing_stops_immediately_when_the_cap_is_lifted)
{
        Rig rig( 60, 60.0, 5.0 );
        rig.frames( 60 );
        CHECK( rig.clock.sleeps > 0 );

        /* The player picks Off mid-match, or a replay's fast-forward starts: the grid is dropped on the
           very next pass, not at the end of a picture. */
        rig.pacer.set_rate( 0 );
        const unsigned long long sleeps_before = rig.clock.sleeps;
        const unsigned long long spins_before = rig.clock.spins;
        rig.frames( 30 );
        CHECK_EQ( rig.clock.sleeps, sleeps_before );
        CHECK_EQ( rig.clock.spins, spins_before );
}

TEST(frame_pacing_yields_when_the_cap_is_above_the_display)
{
        /* 240 on a 60 Hz panel: the display is the limiter, and the schedule says so instead of asking for a
           slot that does not exist and counting every picture as missed. */
        Rig rig( 240, 60.0, 2.0 );
        rig.frames( 300 );

        CHECK_NEAR( rig.mean_ms(), MS_60, 0.05 );
        CHECK( rig.pacer.stats().capped_by_display );
        CHECK( rig.pacer.stats().display_limited > 0 );
        CHECK( rig.pacer.stats().missed <= 3 );
}

TEST(frame_pacing_margin_learns_how_late_the_clock_wakes)
{
        /* A machine whose sleeps come back 600 us late: the coarse margin has to grow past its floor, or the
           precision phase would have to spin 600 us every picture and the deadline would be missed anyway. */
        Rig slow( 60, 60.0, 5.0 );
        slow.clock.overshoot_ns = 600000;
        slow.frames( 60 );
        CHECK( slow.pacer.coarse_margin_ns() > 300000 );
        CHECK_NEAR( slow.mean_ms(), MS_60, 0.05 );

        Rig quick( 60, 60.0, 5.0 );
        quick.clock.overshoot_ns = 20000;
        quick.frames( 60 );
        CHECK( quick.pacer.coarse_margin_ns() < slow.pacer.coarse_margin_ns() );
        CHECK( quick.pacer.coarse_margin_ns() >= 120000 );
}

TEST(frame_pacing_bounds_the_spin_it_pays_for)
{
        /* A clock that wakes a millisecond late, and spins in microsecond steps.  The phase that covers the
           overshoot is capped by the budget - the battery pays it - and the average interval still lands on
           the grid to within a hundredth of a millisecond, because the slots are absolute. */
        Rig rig( 60, 60.0, 5.0 );
        rig.clock.overshoot_ns = 1000000;
        rig.clock.spin_step_ns = 1000;
        rig.frames( 60 );

        const long long per_frame_spin_ns = (long long)rig.clock.spins * rig.clock.spin_step_ns
                / (long long)rig.present_ns.size();
        CHECK( per_frame_spin_ns <= rig.pacer.spin_budget_ns() + rig.clock.spin_step_ns );
        CHECK( rig.pacer.coarse_margin_ns() <= rig.pacer.spin_budget_ns() );
        CHECK_NEAR( rig.mean_ms( 2 ), MS_60, 0.05 );
}

TEST(frame_pacing_spins_only_the_last_stretch)
{
        /* Battery: the spin is what costs cycles, so it is bounded by the margin the machine needs, not by
           the picture.  A 16.7 ms picture must not spin for 16.7 ms. */
        Rig rig( 60, 60.0, 5.0 );
        rig.frames( 200 );

        const double spin_ms = (double)rig.clock.spins * (double)rig.clock.spin_step_ns / 1.0e6;
        const double per_frame = spin_ms / (double)rig.present_ns.size();
        CHECK( per_frame < MS_60 * 0.05 );             // under 5% of the picture
        CHECK( per_frame > 0.0 );                      // and it does sleep rather than only spin
        CHECK( rig.clock.sleeps >= rig.present_ns.size() );

        const zh_frame_pace::FramePaceStats &stats = rig.pacer.stats();
        CHECK( stats.sleeps > 0 );
        CHECK( stats.spins > 0 );
        CHECK_NEAR( stats.present_ms, 0.0, 1.0 );       // the model's presents are on the vblank, not blocking
}

TEST(frame_pacing_report_names_the_numbers_it_measured)
{
        Rig rig( 60, 60.0, 5.0 );
        rig.frames( 300 );
        char line[ 640 ];
        CHECK( rig.pacer.format_report( line, sizeof( line ) ) );
        CHECK( strstr( line, "FRAME PACING:" ) != NULL );
        CHECK( strstr( line, "cap 60" ) != NULL );
        CHECK( strstr( line, "delivered 60.00 fps" ) != NULL );
        CHECK( strstr( line, "p99 16.6" ) != NULL );
        CHECK( strstr( line, "display 60.00 Hz" ) != NULL );
}
