/*
 * Portable cooperative scenario virtual machine.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XMAS_SCENARIO_VM_H
#define XMAS_SCENARIO_VM_H

#include <stdbool.h>
#include <stdint.h>
#include "framebuffer.h"
#include "scenario_image.h"

#define SCENARIO_VM_INSTRUCTION_BUDGET 16U
#define SCENARIO_VM_LOOP_DEPTH         SCENARIO_IMAGE_MAX_LOOP_DEPTH

typedef enum
{
    SCENARIO_FRAME_RESULT_OK = 0,
    SCENARIO_FRAME_RESULT_BUSY,
    SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY,
    SCENARIO_FRAME_RESULT_CLOCK_ERROR,
    SCENARIO_FRAME_RESULT_NOT_INITIALIZED,
    SCENARIO_FRAME_RESULT_INVALID_ARGUMENT
} ScenarioFrameResult_TypeDef;

typedef struct
{
    void *context;
    ScenarioFrameResult_TypeDef (*startFrame)(
        void *context, const RgbFramebuffer_TypeDef *framebuffer);
    bool (*isBusy)(void *context);
} ScenarioFrameTransport_TypeDef;

typedef enum
{
    SCENARIO_VM_STATE_UNINITIALIZED = 0,
    SCENARIO_VM_STATE_STOPPED,
    SCENARIO_VM_STATE_RUNNABLE,
    SCENARIO_VM_STATE_WAITING_TIME,
    SCENARIO_VM_STATE_WAITING_FRAME,
    SCENARIO_VM_STATE_OUTPUT_UNAVAILABLE,
    SCENARIO_VM_STATE_ERROR
} ScenarioVmState_TypeDef;

typedef enum
{
    SCENARIO_VM_ERROR_NONE = 0,
    SCENARIO_VM_ERROR_INVALID_ARGUMENT,
    SCENARIO_VM_ERROR_INVALID_BYTECODE,
    SCENARIO_VM_ERROR_PROGRAM_BOUNDS,
    SCENARIO_VM_ERROR_PIXEL_INDEX,
    SCENARIO_VM_ERROR_LOOP_STACK,
    SCENARIO_VM_ERROR_TRANSPORT
} ScenarioVmError_TypeDef;

typedef struct
{
    uint16_t bodyOffset;
    uint8_t remaining;
} ScenarioVmLoop_TypeDef;

typedef struct
{
    ScenarioFrameTransport_TypeDef transport;
    RgbFramebuffer_TypeDef *framebuffer;
    RgbFramebuffer_TypeDef transmitFramebuffer;
    const uint8_t *bytecode;
    uint16_t bytecodeLength;
    uint16_t programCounter;
    uint32_t waitStartMs;
    uint16_t waitDurationMs;
    ScenarioVmLoop_TypeDef loops[SCENARIO_VM_LOOP_DEPTH];
    uint8_t loopDepth;
    uint8_t brightness;
    ScenarioVmState_TypeDef state;
    ScenarioVmError_TypeDef error;
} ScenarioVm_TypeDef;

/** Initialize a VM with caller-owned logical framebuffer and transport. */
void ScenarioVm_Init(ScenarioVm_TypeDef *vm,
                     RgbFramebuffer_TypeDef *framebuffer,
                     const ScenarioFrameTransport_TypeDef *transport);

/** Validate and start a bounded scenario when the transport is idle. */
bool ScenarioVm_Start(ScenarioVm_TypeDef *vm, const uint8_t *bytecode,
                      uint16_t bytecodeLength);

/** Stop instruction execution without modifying an in-flight transmit buffer. */
void ScenarioVm_Stop(ScenarioVm_TypeDef *vm);

/** Execute at most 16 instructions or advance one cooperative wait state. */
ScenarioVmState_TypeDef ScenarioVm_Process(ScenarioVm_TypeDef *vm,
                                            uint32_t nowMs);

#endif
