/*
 * STM32F103RET6 scheduler and FreeRTOS application hooks.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "scheduler.h"
#include "main.h"
#include "heartbeat.h"
#ifdef MIST_SRAM
#include "ws2812.h"
#include "mist_smooth.h"
#include "mist_profile.h"
static RgbFramebuffer_TypeDef mistFrame;
static MistSmooth_TypeDef mistSmooth;
static volatile uint32_t mistFrames;
#endif
#include "nor_spi1.h"
#include "nor_loader.h"
#include "scenario_ws2812.h"
#include "xmup_control.h"
#include "watchdog.h"
#ifdef W5500_PROBE
#include "w5500_probe.h"
#endif
#ifdef W5500_HTTP
#include "ssd1315.h"
#endif
#include "FreeRTOS.h"
#include "task.h"

#define APPLICATION_STACK_WORDS 256U

_Static_assert(configTICK_RATE_HZ == 1000U && sizeof(TickType_t) == 4U,
               "Application deadlines require 32-bit milliseconds");
_Static_assert(configSUPPORT_STATIC_ALLOCATION && !configSUPPORT_DYNAMIC_ALLOCATION,
               "Only static allocation is allowed");
_Static_assert(configMAX_SYSCALL_INTERRUPT_PRIORITY == 0x50U
               && configKERNEL_INTERRUPT_PRIORITY == 0xF0U,
               "Check RET6 priority encoding");

static TaskHandle_t application;
static StaticTask_t applicationTcb;
static StaticTask_t idleTcb;
_Alignas(8) static StackType_t applicationStack[APPLICATION_STACK_WORDS];
_Alignas(8) static StackType_t idleStack[configMINIMAL_STACK_SIZE];
static Heartbeat_TypeDef heartbeat;
static volatile uint32_t tickSnapshotMs;

/* Debugger-visible minima in StackType_t words; zero before first sample. */
static volatile UBaseType_t applicationStackFreeWords;
static volatile UBaseType_t idleStackFreeWords;

void vApplicationGetIdleTaskMemory(StaticTask_t **tcb, StackType_t **stack,
                                   configSTACK_DEPTH_TYPE *depth)
{
    *tcb = &idleTcb;
    *stack = idleStack;
    *depth = configMINIMAL_STACK_SIZE;
}

void vApplicationIdleHook(void)
{
    __WFI();
}

void vApplicationTickHook(void)
{
    /* The tick hook also runs while scheduling is suspended. Do not call
     * the kernel from the higher-priority DMA interrupt to obtain time. */
    ++tickSnapshotMs;
}

uint32_t System_GetTick(void)
{
    return tickSnapshotMs;
}

_Noreturn void Scheduler_FailSafe(void)
{
    __disable_irq();
    GPIOA->BSRR = GPIO_BSRR_BS4 | GPIO_BSRR_BR8;
    /* Disconnect TIM1 from PA8 even if the failure occurred during output. */
    GPIOA->CRH = (GPIOA->CRH & ~(GPIO_CRH_MODE8 | GPIO_CRH_CNF8))
                 | GPIO_CRH_MODE8_1;
    GPIOB->BSRR = GPIO_BSRR_BS11;
    /* No task, kernel, or transport calls. Let the independent watchdog reset. */
    for (;;) {
        __WFI();
    }
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    (void)name;
    Scheduler_FailSafe();
}

/**
 * @brief Own cooperative application services and watchdog progress.
 * @param context (void*) Unused, always NULL. Runs in task context only.
 */
static void scheduler_RunApplication(void *context)
{
    const uint32_t bit = 1UL << BOARD_HEARTBEAT_PIN;
    uint32_t lastMs = System_GetTick();
    uint32_t sampleMs = lastMs;

    (void)context;
    configASSERT(SysTick->LOAD == (SystemCoreClock / configTICK_RATE_HZ) - 1U);
    configASSERT(NVIC_GetPriority(SysTick_IRQn) == BOARD_IRQ_PRIORITY_LOWEST);
    configASSERT(NVIC_GetPriority(PendSV_IRQn) == BOARD_IRQ_PRIORITY_LOWEST);
    Heartbeat_Init(&heartbeat, lastMs);
#ifdef MIST_SRAM
    configASSERT(WS2812_Init() == WS2812_STATUS_IDLE);
    RgbFramebuffer_Init(&mistFrame, BOARD_WS2812_PIXEL_COUNT);
    configASSERT(MistSmooth_Init(&mistSmooth, mistProfile,
        sizeof(mistProfile) / sizeof(mistProfile[0]), MIST_PROFILE_STEP_MS, lastMs));
#else
    ScenarioWs2812_InitPlayback();
    NorSpi1_Init();
#ifdef W5500_PROBE
    W5500Probe_Init(System_GetTick());
#endif
#ifdef W5500_HTTP
    SSD1315_Init(System_GetTick());
#endif
    NorLoader_Init(lastMs, BOARD_SCENARIO_PIXEL_COUNT);
#if !defined(NOR_UPDATE_PROFILE) && !defined(NOR_LIBRARY_PROFILE)
    bool loading = true;
#endif
    /* Keep local illumination running even if the serial adapter cannot start. */
    bool serialReady = XmupControl_Init();
    if (serialReady) {
        configASSERT(NVIC_GetPriority(USART1_IRQn) == BOARD_IRQ_PRIORITY_USART1);
    }

#endif
    for (;;) {
        uint32_t nowMs = System_GetTick();
        bool on = Heartbeat_Process(&heartbeat, nowMs);
        BOARD_HEARTBEAT_GPIO->BSRR = (on == BOARD_HEARTBEAT_ACTIVE_LOW)
                                    ? (bit << 16U) : bit;

#ifdef MIST_SRAM
        WS2812_Process(nowMs);
        /* Render only between transfers: the DMA ISR encodes from mistFrame. */
        if (!WS2812_IsBusy()) {
            MistSmooth_Render(&mistSmooth, &mistFrame, nowMs);
            configASSERT(WS2812_StartFrame(&mistFrame) == WS2812_RESULT_OK);
            ++mistFrames;
        }
        bool moreWork = false;
#elif defined(NOR_UPDATE_PROFILE) || defined(NOR_LIBRARY_PROFILE)
        bool moreWork = XmupControl_ServiceBoard(nowMs, serialReady);
#ifdef W5500_PROBE
        moreWork = W5500Probe_Process(System_GetTick()) || moreWork;
#endif
#ifdef W5500_HTTP
        SSD1315_Process(System_GetTick());
#endif
#else
        ScenarioWs2812_ProcessPlayback(nowMs);
        bool moreWork = serialReady && XmupControl_Process(nowMs);
        if (loading && NorLoader_Process(nowMs, NorSpi1_Transfer)) {
            loading = false;
            ScenarioWs2812_SelectSource(NorLoader_GetImage());
        }
#endif

        if ((uint32_t)(nowMs - sampleMs) >= 1000U) {
            applicationStackFreeWords = uxTaskGetStackHighWaterMark(NULL);
            idleStackFreeWords = uxTaskGetStackHighWaterMark(xTaskGetIdleTaskHandle());
            sampleMs = nowMs;
        }
        if (nowMs != lastMs) {
            lastMs = nowMs;
            Watchdog_Refresh();
        }
#if !defined(MIST_SRAM) && !defined(NOR_UPDATE_PROFILE) && !defined(NOR_LIBRARY_PROFILE)
        /* Serial work already guarantees a pass; charge only SPI wakeups. */
        if (loading && !moreWork) {
            moreWork = NorSpi1_RequestPass(nowMs);
        }
#endif
        if (!moreWork) {
            (void)ulTaskNotifyTake(pdTRUE, 1U);
        }
    }
}

void Scheduler_NotifyFromIsr(void)
{
    BaseType_t wake = pdFALSE;

    vTaskNotifyGiveFromISR(application, &wake);
    portYIELD_FROM_ISR(wake);
}

_Noreturn void Scheduler_Start(void)
{
    configASSERT(NVIC_GetPriorityGrouping() == BOARD_IRQ_GROUP);
    application = xTaskCreateStatic(scheduler_RunApplication,
        "Application", APPLICATION_STACK_WORDS, NULL, tskIDLE_PRIORITY + 1U,
        applicationStack, &applicationTcb);
    configASSERT(application != NULL);
    vTaskStartScheduler();
    Scheduler_FailSafe();
}
