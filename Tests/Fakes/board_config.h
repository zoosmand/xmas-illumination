#ifndef XMAS_TEST_FAKE_BOARD_CONFIG_H
#define XMAS_TEST_FAKE_BOARD_CONFIG_H

#include <stdint.h>

#define BOARD_WS2812_PIXEL_COUNT 16U
#define BOARD_SCENARIO_PIXEL_COUNT BOARD_WS2812_PIXEL_COUNT
#define BOARD_SCENARIO_LOAD_MAX_ATTEMPTS 3U

typedef struct
{
    volatile uint32_t DEMCR;
} UploadServiceFakeCoreDebug_TypeDef;

typedef struct
{
    volatile uint32_t CTRL;
    volatile uint32_t CYCCNT;
} UploadServiceFakeDwt_TypeDef;

extern UploadServiceFakeCoreDebug_TypeDef uploadServiceFakeCoreDebug;
extern UploadServiceFakeDwt_TypeDef uploadServiceFakeDwt;
extern uint32_t uploadServiceFakeUid[3];

#define CoreDebug (&uploadServiceFakeCoreDebug)
#define DWT (&uploadServiceFakeDwt)
#define CoreDebug_DEMCR_TRCENA_Msk (1UL << 24U)
#define DWT_CTRL_CYCCNTENA_Msk 1UL
#define UPLOAD_SERVICE_UID_ADDRESS ((uintptr_t)uploadServiceFakeUid)

#endif
