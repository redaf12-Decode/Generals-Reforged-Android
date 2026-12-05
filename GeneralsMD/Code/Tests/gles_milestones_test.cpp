// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The first-frame evidence, on the host.  See GlesMilestones.h.
//
// What this proves: each stage is named once and only once, a refusal is named once per reason but
// counted every time, the counters keep a draw asked for apart from a draw submitted and a present
// entered apart from a swap returned, and the outcome sentence does not claim a picture until the
// swap came back.

#include "GlesMilestones.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
static int checks = 0;

static void check(bool condition, const char *what)
{
        ++checks;
        if (!condition) {
                ++failures;
                printf("FAIL: %s\n", what);
        }
}

static bool contains(const std::string &text, const char *part)
{
        return text.find(part) != std::string::npos;
}

static void test_stage_names()
{
        // The tokens the launcher's journal and the log readers match on: renaming one silently
        // would make a stage that happened read as one that did not.
        check(strcmp(Gles_Stage_Name(GlesStage::ContextReady), "GLES_CONTEXT_READY") == 0, "context name");
        check(strcmp(Gles_Stage_Name(GlesStage::DeviceReady), "GLES_DEVICE_READY") == 0, "device name");
        check(strcmp(Gles_Stage_Name(GlesStage::FirstClear), "FIRST_CLEAR") == 0, "clear name");
        check(strcmp(Gles_Stage_Name(GlesStage::DrawRequested), "FIRST_DRAW_REQUEST") == 0, "request name");
        check(strcmp(Gles_Stage_Name(GlesStage::DrawSubmitted), "FIRST_DRAW_SUBMITTED") == 0, "submit name");
        check(strcmp(Gles_Stage_Name(GlesStage::DrawRefused), "FIRST_DRAW_REFUSED") == 0, "refused name");
        check(strcmp(Gles_Stage_Name(GlesStage::PresentBegin), "FIRST_PRESENT_BEGIN") == 0, "present name");
        check(strcmp(Gles_Stage_Name(GlesStage::PresentReturned), "FIRST_PRESENT_RETURNED") == 0, "returned name");
}

static void test_once()
{
        GlesMilestones milestones;
        GlesMilestone line;

        check(milestones.Once(GlesStage::DrawSubmitted, 7, "program=k draws=1/1", &line),
                "the first submit is news");
        check(line.Stage == GlesStage::DrawSubmitted, "the line carries its stage");
        check(line.Frame == 7, "the line carries the frame");
        check(contains(line.Text, "FIRST_DRAW_SUBMITTED"), "the line names the stage");
        check(contains(line.Text, "frame=7"), "the line names the frame");
        check(contains(line.Text, "program=k"), "the line carries the details");

        GlesMilestone again;
        check(!milestones.Once(GlesStage::DrawSubmitted, 8, "program=k", &again),
                "the second submit is not news");
        check(again.Text.empty(), "a repeat leaves the line untouched");

        check(!milestones.Has_Fired(GlesStage::FirstClear), "an unvisited stage has not fired");
        check(milestones.Once(GlesStage::FirstClear, 9, "", &again), "a different stage is its own news");
        check(milestones.Has_Fired(GlesStage::FirstClear), "the stage is recorded");
        check(!contains(again.Text, "  "), "an empty detail leaves no double space");
}

static void test_refusal()
{
        GlesMilestones milestones;
        GlesMilestone line;

        milestones.Refused();
        check(milestones.Refusal("table fog", 3, "draws=1/0 refused=1", &line),
                "the first refusal of a reason is news");
        check(contains(line.Text, "FIRST_DRAW_REFUSED"), "the refusal line names its stage");
        check(contains(line.Text, "reason=table fog"), "the refusal line carries the reason");

        milestones.Refused();
        check(!milestones.Refusal("table fog", 4, "", &line), "the same reason is not named twice");
        check(milestones.Refused_Count() == 2, "a repeated refusal is still counted");
        check(milestones.Refusal("user clip planes", 5, "", &line),
                "a different reason is its own news");
}

static void test_counters()
{
        GlesMilestones milestones;
        check(!milestones.Presented(), "nothing is presented before a swap");
        check(contains(milestones.Outcome(), "no frame has reached the display yet"),
                "the outcome says no frame reached the display");

        milestones.Requested();
        milestones.Requested();
        milestones.Submitted();
        milestones.Cleared();
        milestones.Present_Entered();
        check(milestones.Requests_Count() == 2, "requests are counted");
        check(milestones.Submitted_Count() == 1, "submits are counted apart from requests");
        check(milestones.Presents_Count() == 1 && !milestones.Presented(),
                "entering Present is not a presented frame");
        check(contains(milestones.Outcome(), "no frame has reached the display yet"),
                "a present call alone still claims nothing");

        milestones.Swap_Returned();
        check(milestones.Presented(), "a returned swap is the evidence");
        check(contains(milestones.Outcome(), "a picture was handed to the display"),
                "the outcome names the picture once the swap returned");
        check(contains(milestones.Counters(), "draw requests=2 submitted=1 refused=0"),
                "the counters line reads the numbers");
}

static void test_non_black()
{
        unsigned char black[16] = { 0 };
        check(Gles_Count_Non_Black(black, 4, 8) == 0, "black is black");
        check(Gles_Count_Non_Black(NULL, 4, 8) == 0, "no buffer counts nothing");

        unsigned char alphaOnly[4] = { 0, 0, 0, 255 };
        check(Gles_Count_Non_Black(alphaOnly, 1, 8) == 0, "an opaque black pixel is still black");

        unsigned char dim[4] = { 8, 8, 8, 255 };
        check(Gles_Count_Non_Black(dim, 1, 8) == 0, "the threshold ignores rounding at the bottom");

        unsigned char blue[4] = { 0, 0, 9, 0 };
        check(Gles_Count_Non_Black(blue, 1, 8) == 1, "one channel above the threshold is a picture");

        unsigned char twoPixels[8] = { 0, 0, 0, 255, 0, 40, 0, 255 };
        check(Gles_Count_Non_Black(twoPixels, 2, 8) == 1, "each pixel is judged on its own");
}

int main()
{
        test_stage_names();
        test_once();
        test_refusal();
        test_counters();
        test_non_black();

        if (failures == 0) {
                printf("OK %d checks passed\n", checks);
                return 0;
        }
        printf("%d of %d checks failed\n", failures, checks);
        return 1;
}
