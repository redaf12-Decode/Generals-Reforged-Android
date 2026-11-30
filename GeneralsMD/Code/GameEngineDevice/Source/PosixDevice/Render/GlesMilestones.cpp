// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The session's first-frame evidence.  See GlesMilestones.h.

#include "GlesMilestones.h"

#include <stdio.h>

const char *Gles_Stage_Name(GlesStage stage)
{
        switch (stage) {
        case GlesStage::ContextReady: return "GLES_CONTEXT_READY";
        case GlesStage::DeviceReady: return "GLES_DEVICE_READY";
        case GlesStage::FirstClear: return "FIRST_CLEAR";
        case GlesStage::DrawRequested: return "FIRST_DRAW_REQUEST";
        case GlesStage::DrawSubmitted: return "FIRST_DRAW_SUBMITTED";
        case GlesStage::DrawRefused: return "FIRST_DRAW_REFUSED";
        case GlesStage::PresentBegin: return "FIRST_PRESENT_BEGIN";
        case GlesStage::PresentReturned: return "FIRST_PRESENT_RETURNED";
        }
        return "GLES_UNKNOWN_STAGE";
}

bool GlesMilestones::Once(GlesStage stage, unsigned long long frame, const std::string &details,
        GlesMilestone *line)
{
        const size_t index = (size_t)stage;
        if (index >= Gles_Stage_Count || Fired[index]) {
                return false;
        }
        Fired[index] = true;
        if (line != NULL) {
                char head[64];
                snprintf(head, sizeof(head), " frame=%llu", frame);
                line->Stage = stage;
                line->Frame = frame;
                line->Text = Gles_Stage_Name(stage);
                line->Text += head;
                if (!details.empty()) {
                        line->Text += " ";
                        line->Text += details;
                }
        }
        return true;
}

bool GlesMilestones::Refusal(const std::string &reason, unsigned long long frame,
        const std::string &details, GlesMilestone *line)
{
        // A reason that repeats every frame would fill the log; the first of each is the news.
        if (!NamedRefusals.insert(reason).second) {
                return false;
        }
        if (line != NULL) {
                char head[64];
                snprintf(head, sizeof(head), " frame=%llu", frame);
                line->Stage = GlesStage::DrawRefused;
                line->Frame = frame;
                line->Text = Gles_Stage_Name(GlesStage::DrawRefused);
                line->Text += head;
                line->Text += " reason=";
                line->Text += reason;
                if (!details.empty()) {
                        line->Text += " ";
                        line->Text += details;
                }
        }
        return true;
}

std::string GlesMilestones::Counters() const
{
        char text[160];
        snprintf(text, sizeof(text), "draw requests=%llu submitted=%llu refused=%llu clears=%llu presents=%llu swaps=%llu",
                DrawsRequested, DrawsSubmitted, DrawsRefused, Clears, PresentsEntered, SwapsReturned);
        return text;
}

std::string GlesMilestones::Outcome() const
{
        if (SwapsReturned > 0) {
                char text[96];
                snprintf(text, sizeof(text), "a picture was handed to the display (swaps=%llu)", SwapsReturned);
                return text;
        }
        char text[160];
        snprintf(text, sizeof(text), "no frame has reached the display yet (%llu present calls entered, none returned)",
                PresentsEntered);
        return text;
}

unsigned Gles_Count_Non_Black(const unsigned char *rgba, size_t pixels, unsigned threshold)
{
        if (rgba == NULL) {
                return 0;
        }
        unsigned nonBlack = 0;
        for (size_t pixel = 0; pixel < pixels; ++pixel) {
                const unsigned char *channels = rgba + pixel * 4;
                // The alpha byte is not the picture: a surface read back opaque but black is a black
                // frame, and D3D9's X8R8G8B8 leaves the fourth byte undefined.
                if (channels[0] > threshold || channels[1] > threshold || channels[2] > threshold) {
                        ++nonBlack;
                }
        }
        return nonBlack;
}
