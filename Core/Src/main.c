/*
 * Xmas Illumination firmware.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stddef.h>
#include "main.h"
#include "board_config.h"
#include "button.h"
#include "button_gpio.h"
#include "eeprom.h"
#include "eeprom_i2c1.h"
#include "heartbeat.h"
#include "i2c1.h"
#include "scenario_fallback.h"
#include "scenario_loader.h"
#include "scenario_player.h"
#include "scenario_vm.h"
#include "scenario_ws2812.h"
#include "system_clock.h"
#include "upload_service.h"
#include "watchdog.h"
#include "ws2812.h"

volatile uint32_t systemTickMs;
static Button_TypeDef button;
static Heartbeat_TypeDef heartbeat;
static ScenarioLoader_TypeDef scenarioLoader;
static ScenarioPlayer_TypeDef scenarioPlayer;
static ScenarioVm_TypeDef scenarioVm;
static Storage_InterfaceTypeDef scenarioStorage;
static RgbFramebuffer_TypeDef scenarioFramebuffer;
static uint8_t scenarioImageCache[SCENARIO_IMAGE_CAPACITY];
static ScenarioLoaderStatus_TypeDef previousLoaderStatus;
static uint32_t storageErrorStartMs;
static bool scenarioSourceSelected;

typedef enum
{
    UPLOAD_LIFECYCLE_NORMAL = 0,
    UPLOAD_LIFECYCLE_STOPPING_PLAYER,
    UPLOAD_LIFECYCLE_UPDATING,
    UPLOAD_LIFECYCLE_RELOADING
} UploadLifecycleState_TypeDef;

static UploadLifecycleState_TypeDef uploadLifecycleState;

int main(void)
{
    Eeprom_ConfigTypeDef eepromConfig = {
        BOARD_EEPROM_DEVICE_ADDRESS,
        BOARD_EEPROM_WRITE_POLL_ATTEMPTS,
        true
    };
    uint32_t nowMs;

    Board_Init();
    nowMs = System_GetTick();
    Button_Init(&button, ButtonGpio_IsPressed(), nowMs,
                BOARD_BUTTON_DEBOUNCE_MS);
    Heartbeat_Init(&heartbeat, nowMs);
    Eeprom_Init(NULL, EepromI2C1_GetTransport(), &eepromConfig);
    scenarioStorage.read = Eeprom_Read;
    scenarioStorage.write = NULL;
    scenarioStorage.capacity = EEPROM_FT24C04_CAPACITY;
    /* UploadService shares the global transport configured above. */
    (void)UploadService_Init(true);
    ScenarioLoader_Init(&scenarioLoader, &scenarioStorage, scenarioImageCache,
                        sizeof(scenarioImageCache), BOARD_WS2812_PIXEL_COUNT,
                        BOARD_SCENARIO_LOAD_MAX_ATTEMPTS);
    RgbFramebuffer_Init(&scenarioFramebuffer, BOARD_WS2812_PIXEL_COUNT);
    ScenarioVm_Init(&scenarioVm, &scenarioFramebuffer,
                    ScenarioWs2812_GetTransport());
    ScenarioPlayer_Init(&scenarioPlayer, &scenarioVm,
                        ScenarioWs2812_GetTransport(),
                        BOARD_WS2812_PIXEL_COUNT,
                        ScenarioFallback_GetBytecode(),
                        ScenarioFallback_GetLength());
    Watchdog_Init();

    for (;;) {
        bool heartbeatOn;
        bool pressEvent;
        uint32_t bit = 1UL << BOARD_HEARTBEAT_PIN;

        nowMs = System_GetTick();
        heartbeatOn = Heartbeat_Process(&heartbeat, nowMs);
        pressEvent = Button_Process(&button, ButtonGpio_IsPressed(), nowMs);

        if (heartbeatOn != BOARD_HEARTBEAT_ACTIVE_LOW) {
            BOARD_HEARTBEAT_GPIO->BSRR = bit;
        } else {
            BOARD_HEARTBEAT_GPIO->BRR = bit;
        }

        UploadService_Process(nowMs);
        if (uploadLifecycleState == UPLOAD_LIFECYCLE_NORMAL
            && UploadService_RequiresMaintenance()) {
            ScenarioPlayer_StopAfterBlack(&scenarioPlayer);
            uploadLifecycleState = UPLOAD_LIFECYCLE_STOPPING_PLAYER;
        } else if (uploadLifecycleState == UPLOAD_LIFECYCLE_UPDATING
                   && UploadService_IsTerminal()) {
            ScenarioLoader_Restart(&scenarioLoader);
            previousLoaderStatus = SCENARIO_LOADER_STATUS_UNINITIALIZED;
            scenarioSourceSelected = false;
            uploadLifecycleState = UPLOAD_LIFECYCLE_RELOADING;
        }

        WS2812_Process(nowMs);
        if (uploadLifecycleState == UPLOAD_LIFECYCLE_NORMAL
            || uploadLifecycleState == UPLOAD_LIFECYCLE_RELOADING) {
            ScenarioLoaderStatus_TypeDef loaderStatus
                = ScenarioLoader_Process(&scenarioLoader);

            if (loaderStatus != previousLoaderStatus) {
                previousLoaderStatus = loaderStatus;
                if (loaderStatus == SCENARIO_LOADER_STATUS_VALID) {
                    const ScenarioImage_TypeDef *image
                        = ScenarioLoader_GetImage(&scenarioLoader);

                    if (image != NULL) {
                        ScenarioPlayer_SetImage(&scenarioPlayer, image);
                        scenarioSourceSelected = true;
                        uploadLifecycleState = UPLOAD_LIFECYCLE_NORMAL;
                    }
                } else if (loaderStatus
                           == SCENARIO_LOADER_STATUS_INVALID_IMAGE) {
                    ScenarioPlayer_UseFallback(&scenarioPlayer);
                    scenarioSourceSelected = true;
                    uploadLifecycleState = UPLOAD_LIFECYCLE_NORMAL;
                } else if (loaderStatus
                           == SCENARIO_LOADER_STATUS_STORAGE_ERROR) {
                    storageErrorStartMs = nowMs;
                    if (!scenarioSourceSelected
                        || !scenarioPlayer.usingFallback) {
                        ScenarioPlayer_UseFallback(&scenarioPlayer);
                        scenarioSourceSelected = true;
                    }
                    uploadLifecycleState = UPLOAD_LIFECYCLE_NORMAL;
                }
            }

            if (loaderStatus == SCENARIO_LOADER_STATUS_STORAGE_ERROR
                && (uint32_t)(nowMs - storageErrorStartMs)
                   >= BOARD_SCENARIO_STORAGE_RETRY_MS) {
                ScenarioLoader_Restart(&scenarioLoader);
                storageErrorStartMs = nowMs;
            }
        }

        if (scenarioSourceSelected
            || uploadLifecycleState == UPLOAD_LIFECYCLE_STOPPING_PLAYER
            || uploadLifecycleState == UPLOAD_LIFECYCLE_UPDATING) {
            ScenarioPlayerState_TypeDef playerState = ScenarioPlayer_Process(
                &scenarioPlayer,
                uploadLifecycleState == UPLOAD_LIFECYCLE_NORMAL
                    ? pressEvent : false,
                nowMs);

            if (uploadLifecycleState == UPLOAD_LIFECYCLE_STOPPING_PLAYER
                && playerState == SCENARIO_PLAYER_STATE_STOPPED
                && UploadService_SetMaintenanceReady()) {
                uploadLifecycleState = UPLOAD_LIFECYCLE_UPDATING;
            } else if (uploadLifecycleState
                       == UPLOAD_LIFECYCLE_STOPPING_PLAYER
                       && (playerState
                           == SCENARIO_PLAYER_STATE_OUTPUT_UNAVAILABLE
                           || playerState == SCENARIO_PLAYER_STATE_ERROR)
                       && UploadService_CancelMaintenance()) {
                ScenarioLoader_Restart(&scenarioLoader);
                previousLoaderStatus = SCENARIO_LOADER_STATUS_UNINITIALIZED;
                scenarioSourceSelected = false;
                uploadLifecycleState = UPLOAD_LIFECYCLE_RELOADING;
            }
        }
        Watchdog_Refresh();
        __WFI();
    }
}

void Board_Init(void)
{
    (void)SystemClock_Init();

    RCC->APB2ENR |= BOARD_HEARTBEAT_GPIO_PORT_CLOCK;
    BOARD_HEARTBEAT_GPIO->CRH &= ~(0xFUL << ((BOARD_HEARTBEAT_PIN - 8U) * 4U));
    BOARD_HEARTBEAT_GPIO->CRH |= 0x2UL << ((BOARD_HEARTBEAT_PIN - 8U) * 4U);
    BOARD_HEARTBEAT_GPIO->BRR = 1UL << BOARD_HEARTBEAT_PIN;
    ButtonGpio_Init();
    I2C1_Init(NULL);
    System_TickInit();
    (void)WS2812_Init();
}

void System_TickInit(void)
{
    (void)SysTick_Config(SystemCoreClock / 1000U);
}

uint32_t System_GetTick(void)
{
    return systemTickMs;
}
