// SPDX-License-Identifier: BSD-2-Clause-Patent
// Picture times for iOS (boot argument picture-time=<us>, 0 or absent: off). CoreAnimation starts every frame with a timer of its own. It
// moves that timer onto the panel's clock only if the display reports when each picture appeared (Presentation_time); without a report the
// timer keeps the phase it was created with and slides against the panel.
//
// The timer then fires at the reported times plus whole refreshes. A frame may start only if the picture before the last one is on the
// screen, and this driver learns that a little after the panel took it. So what is reported is not the moment itself but <us> after it,
// one refresh earlier: always in the past (CoreAnimation sleeps for a time up to 1.5 ms ahead and drops a later one), and one refresh more or
// less does not change the phase.
#pragma once
#include <stdint.h>
namespace native_picture_time {
static constexpr uint32_t kMostUs=8000;
struct Reference {
    uint64_t last;   // the last time reported, mach_absolute_time
    // latched: when the panel took this picture, 0 if that was not seen, or seen late (a copied or blank frame, a coarse wake past the latch).
    // Such a frame gets the latest time on the grid of the last one: it must not move the phase. Cancelled frames are not reported; the next
    // report also clears CoreAnimation's records of the frames before it.
    uint64_t report(uint64_t latched,uint64_t interval,uint64_t after,uint64_t now) {
        if(!interval)return 0;
        if(latched && latched<=now && latched>=interval && after<interval)last=latched-interval+after;
        else if(last && last<=now)last+=(now-last)/interval*interval;
        else last=now;
        return last;
    }
};
}
