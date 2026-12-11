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

/** @brief Portable results returned by a non-blocking frame transport. */
typedef enum
{
    SCENARIO_FRAME_RESULT_OK = 0,
    SCENARIO_FRAME_RESULT_BUSY,
    SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY,
    SCENARIO_FRAME_RESULT_CLOCK_ERROR,
    SCENARIO_FRAME_RESULT_NOT_INITIALIZED,
    SCENARIO_FRAME_RESULT_INVALID_ARGUMENT
} ScenarioFrameResult_TypeDef;

/**
  * @brief Injected transport retained by value for the VM lifetime.
  * @param context (void*) Caller-owned callback context.
  * @param startFrame Starts transmission and retains framebuffer while busy.
  * @param isBusy Reports frame, reset-low, or recovery activity.
  */
typedef struct
{
    void *context;
    ScenarioFrameResult_TypeDef (*startFrame)(
        void *context, const RgbFramebuffer_TypeDef *framebuffer);
    bool (*isBusy)(void *context);
} ScenarioFrameTransport_TypeDef;

/** @brief Cooperative VM execution state. */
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

/** @brief Terminal VM error classification. */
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

/**
  * @brief One bounded LOOP execution frame.
  * @param bodyOffset (uint16_t) Byte offset of the first loop-body instruction.
  * @param remaining (uint8_t) Iterations remaining; zero means infinite.
  */
typedef struct
{
    uint16_t bodyOffset;
    uint8_t remaining;
} ScenarioVmLoop_TypeDef;

/**
  * @brief Complete fixed-allocation VM context.
  *
  * The logical framebuffer and bytecode remain caller-owned. The VM owns a
  * separate scaled transmit framebuffer that remains immutable while the
  * injected transport is busy. Process only from cooperative task context.
  */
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

/**
  * @brief Initialize a VM with caller-owned logical framebuffer and transport.
  * @param vm (ScenarioVm_TypeDef*) State retained by the caller.
  * @param framebuffer (RgbFramebuffer_TypeDef*) Logical pixels retained by VM.
  * @param transport (const ScenarioFrameTransport_TypeDef*) Callbacks copied.
  */
void ScenarioVm_Init(ScenarioVm_TypeDef *vm,
                     RgbFramebuffer_TypeDef *framebuffer,
                     const ScenarioFrameTransport_TypeDef *transport);

/**
  * @brief Validate and start bytecode while the transport is idle.
  * @param vm (ScenarioVm_TypeDef*) Initialized VM.
  * @param bytecode (const uint8_t*) Immutable bytes retained until stopped.
  * @param bytecodeLength (uint16_t) Scenario length including final END.
  * @retval (bool) true when execution started; false on busy or invalid input.
  */
bool ScenarioVm_Start(ScenarioVm_TypeDef *vm, const uint8_t *bytecode,
                      uint16_t bytecodeLength);

/**
  * @brief Stop execution without modifying an in-flight transmit buffer.
  * @param vm (ScenarioVm_TypeDef*) Initialized VM.
  */
void ScenarioVm_Stop(ScenarioVm_TypeDef *vm);

/**
  * @brief Execute at most 16 instructions or advance one wait state.
  * @param vm (ScenarioVm_TypeDef*) Active VM; task context only.
  * @param nowMs (uint32_t) Current monotonic millisecond tick.
  * @retval (ScenarioVmState_TypeDef) State after bounded processing.
  */
ScenarioVmState_TypeDef ScenarioVm_Process(ScenarioVm_TypeDef *vm,
                                            uint32_t nowMs);

#endif
