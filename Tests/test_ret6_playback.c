/* Exercise the RET6 player, fallback and adapter with a retaining fake strip. */
#include <assert.h>
#include <string.h>
#include "scenario_ws2812.h"
#include "ws2812.h"

static const RgbFramebuffer_TypeDef *retained;
static RgbFramebuffer_TypeDef snapshot;
static uint32_t errors;
static uint32_t starts;
static bool clockFault;

_Static_assert(sizeof(snapshot.pixels) == 60U, "Expected 20 packed RGB pixels");

uint16_t WS2812_GetPixelCount(void)
{
    return 20U;
}

WS2812_Status_TypeDef WS2812_Init(void)
{
    retained = NULL;
    errors = 0U;
    starts = 0U;
    return clockFault ? WS2812_STATUS_CLOCK_ERROR : WS2812_STATUS_IDLE;
}

uint32_t WS2812_GetTransferErrorCount(void)
{
    return errors;
}

bool WS2812_IsBusy(void)
{
    return retained != NULL;
}

void WS2812_Process(uint32_t nowMs)
{
    (void)nowMs;
    if (retained != NULL) {
        assert(memcmp(retained, &snapshot, sizeof(snapshot)) == 0);
    }
}

WS2812_Result_TypeDef WS2812_StartFrame(const RgbFramebuffer_TypeDef *frame)
{
    assert(retained == NULL);
    assert(frame->pixelCount == 20U);
    ++starts;
    if (clockFault) {
        return WS2812_RESULT_CLOCK_ERROR;
    }
    retained = frame;
    snapshot = *frame;
    return WS2812_RESULT_OK;
}

static void expectFrame(uint32_t number, uint8_t red)
{
    assert(starts == number && retained != NULL);
    for (unsigned i = 0U; i < 20U; ++i) {
        assert(retained->pixels[i].red == red);
        assert(retained->pixels[i].green == 0U);
        assert(retained->pixels[i].blue == 0U);
    }
}

int main(void)
{
    ScenarioWs2812_InitPlayback();
    ScenarioWs2812_ProcessPlayback(0U);
    ScenarioWs2812_ProcessPlayback(1U);
    expectFrame(1U, 0U);
    ++errors; /* Failed black must be retried after the reset-low interval. */
    ScenarioWs2812_ProcessPlayback(2U);
    retained = NULL;
    ScenarioWs2812_ProcessPlayback(3U);
    ScenarioWs2812_ProcessPlayback(4U);
    expectFrame(2U, 0U);
    retained = NULL;
    for (uint32_t t = 5U; t < 105U; ++t) {
        ScenarioWs2812_ProcessPlayback(t);
        assert(starts == 2U);
    }
    for (uint32_t t = 105U; t <= 107U; ++t) {
        ScenarioWs2812_ProcessPlayback(t);
    }
    expectFrame(3U, 32U);
    ScenarioWs2812_ProcessPlayback(108U);
    expectFrame(3U, 32U);
    for (uint32_t cycle = 0U; cycle < 4U; ++cycle) {
        retained = NULL;
        uint32_t start = 109U + 502U * cycle;
        for (uint32_t t = start; t <= start + 501U; ++t) {
            ScenarioWs2812_ProcessPlayback(t);
        }
        expectFrame(4U + cycle, cycle % 2U == 0U ? 0U : 32U);
    }
    ++errors; /* A failed colour frame also restarts through black. */
    ScenarioWs2812_ProcessPlayback(2117U);
    retained = NULL;
    ScenarioWs2812_ProcessPlayback(2118U);
    ScenarioWs2812_ProcessPlayback(2119U);
    expectFrame(8U, 0U);

    /* Reject requests during black, then pause while red is still retained. */
    assert(!ScenarioWs2812_RequestNext(2119U));
    retained = NULL;
    for (uint32_t t = 2120U; t <= 2222U; ++t) {
        ScenarioWs2812_ProcessPlayback(t);
    }
    expectFrame(9U, 32U);
    assert(ScenarioWs2812_RequestNext(2222U));
    assert(!ScenarioWs2812_RequestNext(2222U));
    expectFrame(9U, 32U);
    retained = NULL;
    ScenarioWs2812_ProcessPlayback(2223U);
    ScenarioWs2812_ProcessPlayback(2224U);
    expectFrame(10U, 0U);
    ++errors; /* Failed pause frame must retry black, not resume playback. */
    retained = NULL;
    ScenarioWs2812_ProcessPlayback(2225U);
    ScenarioWs2812_ProcessPlayback(2226U);
    expectFrame(11U, 0U);
    retained = NULL;
    for (uint32_t t = 2227U; t < 3000U; ++t) {
        ScenarioWs2812_ProcessPlayback(t);
    }
    assert(starts == 11U);
    assert(ScenarioWs2812_RequestNext(3000U));
    assert(!ScenarioWs2812_RequestNext(3000U));
    ScenarioWs2812_ProcessPlayback(3001U);
    expectFrame(12U, 0U);
    retained = NULL;
    for (uint32_t t = 3002U; t <= 3104U; ++t) {
        ScenarioWs2812_ProcessPlayback(t);
    }
    expectFrame(13U, 32U);

    clockFault = true;
    ScenarioWs2812_InitPlayback();
    for (uint32_t t = 0U; t < 1000U; ++t) {
        ScenarioWs2812_ProcessPlayback(t);
    }
    assert(starts == 1U && retained == NULL);
    assert(!ScenarioWs2812_RequestNext(1000U));
    return 0;
}
