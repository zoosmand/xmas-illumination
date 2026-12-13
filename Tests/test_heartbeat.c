/* Host-side checks of the production heartbeat, including tick rollover. */
#include <assert.h>
#include "heartbeat.h"

static void checkCycle(uint32_t startMs)
{
    Heartbeat_TypeDef heartbeat;

    Heartbeat_Init(&heartbeat, startMs);
    assert(!heartbeat.outputOn);
    for (uint32_t elapsed = 0U; elapsed < 2800U; ++elapsed) {
        uint32_t phase = elapsed % 1400U;
        bool expected = phase < 50U || (phase >= 150U && phase < 200U);

        assert(Heartbeat_Process(&heartbeat, startMs + elapsed) == expected);
        assert(heartbeat.outputOn == expected);
    }
}

int main(void)
{
    checkCycle(0U);
    checkCycle(UINT32_MAX - 170U);
    return 0;
}
