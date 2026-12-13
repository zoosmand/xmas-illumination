/*
 * Static STM32F103RET6 scheduler configuration.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_FREERTOS_CONFIG_H
#define XMAS_FREERTOS_CONFIG_H

#include "board_config.h"

#if !defined(STM32F103xE)
#error "FreeRTOS is only supported on the RET6 target"
#endif

/* Board_Init finalizes SystemCoreClock before the port programs SysTick. */
#define configCPU_CLOCK_HZ                      SystemCoreClock
#define configTICK_RATE_HZ                      1000U
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  0
#define configUSE_TICKLESS_IDLE                 0
#define configMAX_PRIORITIES                    2U
#define configMINIMAL_STACK_SIZE                128U
#define configMAX_TASK_NAME_LEN                 12U
#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        0
#define configUSE_TIMERS                        0
#define configUSE_TASK_NOTIFICATIONS            1
#define configUSE_IDLE_HOOK                     1
#define configUSE_TICK_HOOK                     1
#define configCHECK_FOR_STACK_OVERFLOW          2
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetIdleTaskHandle          1

#define configPRIO_BITS                         __NVIC_PRIO_BITS
#define configKERNEL_INTERRUPT_PRIORITY         (BOARD_IRQ_PRIORITY_LOWEST << (8U - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (BOARD_IRQ_SYSCALL_CEILING << (8U - configPRIO_BITS))
#define configCHECK_HANDLER_INSTALLATION        1
#define vPortSVCHandler                         SVC_Handler
#define xPortPendSVHandler                      PendSV_Handler
#define xPortSysTickHandler                     SysTick_Handler

/** @brief Force safe outputs and stop watchdog servicing. Never returns. */
_Noreturn void Scheduler_FailSafe(void);
#define configASSERT(condition) do { if (!(condition)) { Scheduler_FailSafe(); } } while (0)

#endif
