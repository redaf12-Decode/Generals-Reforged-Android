// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// What a session's start can prove about the picture on the display, kept apart from the renderer so
// the answers can be read on a host as well as on a phone.
//
// Three things are told apart that used to be one: a draw the engine *asked for*, a draw that reached
// the driver, and a present whose swap *returned*.  Only the last one says a picture was handed to
// the display, and even it does not say the picture is not black - that is what the first-frame
// sample is for, and it is taken once rather than every frame.

#ifndef GLESMILESTONES_H
#define GLESMILESTONES_H

#include <set>
#include <string>

/// The one-shot stages of a session's first frame.  Each is named once by the device, so a log that
/// has no line for a stage means "never happened", not "was quiet".
enum class GlesStage
{
        ContextReady,     ///< a GLES context was made current (again, after a loss)
        DeviceReady,      ///< the device made its surfaces and reset its state
        FirstClear,       ///< the first clear that reached the frame's target
        DrawRequested,    ///< the first draw the engine asked for, before anything can refuse it
        DrawSubmitted,    ///< the first draw that reached the driver
        DrawRefused,      ///< the first draw refused, with the reason
        PresentBegin,     ///< Present() entered on a frame the engine finished
        PresentReturned,  ///< the swap returned: the only evidence here of a picture handed over
};

/// The stages' count, for the flags array.
const size_t Gles_Stage_Count = 8;

const char *Gles_Stage_Name(GlesStage stage);

/// One milestone, ready to print: "FIRST_DRAW_SUBMITTED frame=1 draws=1/1 refused=0 ...".
struct GlesMilestone
{
        GlesStage Stage = GlesStage::ContextReady;
        unsigned long long Frame = 0;
        std::string Text;
};

/// The start's own counters and one-shot lines.  Not a renderer: it is told what happened.
class GlesMilestones
{
public:
        /// Records the first occurrence of a once-only stage.  False after the first, with *line
        /// untouched, so a caller can print only what is news.
        bool Once(GlesStage stage, unsigned long long frame, const std::string &details, GlesMilestone *line);

        /// Records a refusal and names the first of each reason; a reason that repeats every frame is
        /// counted but not printed again.
        bool Refusal(const std::string &reason, unsigned long long frame, const std::string &details,
                GlesMilestone *line);

        void Requested() { ++DrawsRequested; }
        void Submitted() { ++DrawsSubmitted; }
        void Refused() { ++DrawsRefused; }
        void Cleared() { ++Clears; }
        /// Present() was entered on a finished frame.  This is *not* proof of a visible frame: the
        /// call can fail, and the swap can fail after it.
        void Present_Entered() { ++PresentsEntered; }
        /// The swap returned.  The only thing here that says the display was given the picture.
        void Swap_Returned() { ++SwapsReturned; }

        unsigned long long Requests_Count() const { return DrawsRequested; }
        unsigned long long Submitted_Count() const { return DrawsSubmitted; }
        unsigned long long Refused_Count() const { return DrawsRefused; }
        unsigned long long Presents_Count() const { return PresentsEntered; }
        unsigned long long Swaps_Count() const { return SwapsReturned; }
        bool Presented() const { return SwapsReturned > 0; }
        bool Has_Fired(GlesStage stage) const { return (size_t)stage < Gles_Stage_Count && Fired[(size_t)stage]; }

        /// "draws=3/2 refused=1 ..." - the counters, for a line that has no room for a sentence.
        std::string Counters() const;
        /// What the counters amount to, in one sentence, for the engine's own stage report.
        std::string Outcome() const;

private:
        bool Fired[Gles_Stage_Count] = {};
        std::set<std::string> NamedRefusals;
        unsigned long long DrawsRequested = 0;
        unsigned long long DrawsSubmitted = 0;
        unsigned long long DrawsRefused = 0;
        unsigned long long Clears = 0;
        unsigned long long PresentsEntered = 0;
        unsigned long long SwapsReturned = 0;
};

/// Counts the pixels of an RGBA buffer that are not black, ignoring the alpha byte.  A surface read
/// back opaque but black is a black frame, and X8R8G8B8 leaves its fourth byte undefined.
unsigned Gles_Count_Non_Black(const unsigned char *rgba, size_t pixels, unsigned threshold);

#endif // GLESMILESTONES_H
