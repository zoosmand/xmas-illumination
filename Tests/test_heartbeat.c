/* Host-side heartbeat timing checks. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>

#define BOARD_HEARTBEAT_FLASH_MS 50U
#define BOARD_HEARTBEAT_PERIOD_MS 1400U
#define BOARD_HEARTBEAT_GAP_MS 100U

static bool heartbeatOutput(uint32_t elapsedMs)
{
    uint32_t secondStart = BOARD_HEARTBEAT_FLASH_MS + BOARD_HEARTBEAT_GAP_MS;
    return elapsedMs < BOARD_HEARTBEAT_FLASH_MS
        || (elapsedMs >= secondStart
            && elapsedMs < secondStart + BOARD_HEARTBEAT_FLASH_MS);
}

int main(void)
{
    assert(heartbeatOutput(0U));
    assert(heartbeatOutput(49U));
    assert(!heartbeatOutput(50U));
    assert(!heartbeatOutput(99U));
    assert(heartbeatOutput(150U));
    assert(heartbeatOutput(199U));
    assert(!heartbeatOutput(200U));
    assert(!heartbeatOutput(1399U));
    return 0;
}
