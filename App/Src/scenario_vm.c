/*
 * Portable cooperative scenario virtual machine.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "scenario_vm.h"
#include <stddef.h>

static uint16_t scenarioVm_ReadU16(const uint8_t *bytes)
{
    return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U));
}

static ScenarioVmState_TypeDef scenarioVm_Fail(ScenarioVm_TypeDef *vm,
                                                ScenarioVmError_TypeDef error)
{
    vm->error = error;
    vm->state = SCENARIO_VM_STATE_ERROR;
    return vm->state;
}

static bool scenarioVm_HasBytes(const ScenarioVm_TypeDef *vm, uint8_t length)
{
    return (uint32_t)vm->programCounter + length <= vm->bytecodeLength;
}

static uint8_t scenarioVm_Scale(uint8_t component, uint8_t brightness)
{
    return (uint8_t)(((uint16_t)component * brightness + 127U) / 255U);
}

static void scenarioVm_PrepareFrame(ScenarioVm_TypeDef *vm)
{
    uint16_t index;

    vm->transmitFramebuffer.pixelCount = vm->framebuffer->pixelCount;
    for (index = 0U; index < vm->framebuffer->pixelCount; index++) {
        vm->transmitFramebuffer.pixels[index].red = scenarioVm_Scale(
            vm->framebuffer->pixels[index].red, vm->brightness);
        vm->transmitFramebuffer.pixels[index].green = scenarioVm_Scale(
            vm->framebuffer->pixels[index].green, vm->brightness);
        vm->transmitFramebuffer.pixels[index].blue = scenarioVm_Scale(
            vm->framebuffer->pixels[index].blue, vm->brightness);
    }
}

void ScenarioVm_Init(ScenarioVm_TypeDef *vm,
                     RgbFramebuffer_TypeDef *framebuffer,
                     const ScenarioFrameTransport_TypeDef *transport)
{
    if (vm == NULL) {
        return;
    }

    vm->framebuffer = framebuffer;
    vm->bytecode = NULL;
    vm->bytecodeLength = 0U;
    vm->programCounter = 0U;
    vm->waitStartMs = 0U;
    vm->waitDurationMs = 0U;
    vm->loopDepth = 0U;
    vm->brightness = 255U;
    vm->error = SCENARIO_VM_ERROR_NONE;

    if (transport != NULL) {
        vm->transport = *transport;
    } else {
        vm->transport.context = NULL;
        vm->transport.startFrame = NULL;
        vm->transport.isBusy = NULL;
    }

    if (framebuffer == NULL || framebuffer->pixelCount == 0U
        || framebuffer->pixelCount > FRAMEBUFFER_MAX_PIXELS
        || vm->transport.startFrame == NULL || vm->transport.isBusy == NULL) {
        vm->state = SCENARIO_VM_STATE_UNINITIALIZED;
        vm->error = SCENARIO_VM_ERROR_INVALID_ARGUMENT;
        return;
    }

    RgbFramebuffer_Init(&vm->transmitFramebuffer, framebuffer->pixelCount);
    vm->state = SCENARIO_VM_STATE_STOPPED;
}

bool ScenarioVm_Start(ScenarioVm_TypeDef *vm, const uint8_t *bytecode,
                      uint16_t bytecodeLength)
{
    ScenarioImageStatus_TypeDef validationStatus;

    if (vm == NULL || vm->state == SCENARIO_VM_STATE_UNINITIALIZED
        || bytecode == NULL || bytecodeLength == 0U
        || vm->transport.isBusy(vm->transport.context)) {
        return false;
    }

    /* A wide raw-bytecode test can SHIFT across the entire framebuffer.
     * Keep literal SET_PIXEL addresses inside the v1 validator's window. */
    uint16_t literalCount = vm->framebuffer->pixelCount;
#if FRAMEBUFFER_MAX_PIXELS > SCENARIO_IMAGE_MAX_PIXELS
    if (literalCount > SCENARIO_IMAGE_MAX_PIXELS) literalCount = SCENARIO_IMAGE_MAX_PIXELS;
#endif
    validationStatus = ScenarioImage_ValidateBytecode(
        bytecode, bytecodeLength, (uint8_t)literalCount);
    if (validationStatus != SCENARIO_IMAGE_STATUS_OK) {
        scenarioVm_Fail(vm, SCENARIO_VM_ERROR_INVALID_BYTECODE);
        return false;
    }

    vm->bytecode = bytecode;
    vm->bytecodeLength = bytecodeLength;
    vm->programCounter = 0U;
    vm->waitStartMs = 0U;
    vm->waitDurationMs = 0U;
    vm->loopDepth = 0U;
    vm->brightness = 255U;
    vm->error = SCENARIO_VM_ERROR_NONE;
    RgbFramebuffer_Clear(vm->framebuffer);
    vm->state = SCENARIO_VM_STATE_RUNNABLE;
    return true;
}

void ScenarioVm_Stop(ScenarioVm_TypeDef *vm)
{
    if (vm == NULL || vm->state == SCENARIO_VM_STATE_UNINITIALIZED) {
        return;
    }

    vm->state = SCENARIO_VM_STATE_STOPPED;
    vm->error = SCENARIO_VM_ERROR_NONE;
}

ScenarioVmState_TypeDef ScenarioVm_Process(ScenarioVm_TypeDef *vm,
                                            uint32_t nowMs)
{
    uint8_t executed = 0U;

    if (vm == NULL) {
        return SCENARIO_VM_STATE_ERROR;
    }

    if (vm->state == SCENARIO_VM_STATE_WAITING_FRAME) {
        if (vm->transport.isBusy(vm->transport.context)) {
            return vm->state;
        }
        vm->state = SCENARIO_VM_STATE_RUNNABLE;
        return vm->state;
    }

    if (vm->state == SCENARIO_VM_STATE_WAITING_TIME) {
        if ((uint32_t)(nowMs - vm->waitStartMs) < vm->waitDurationMs) {
            return vm->state;
        }
        vm->state = SCENARIO_VM_STATE_RUNNABLE;
    }

    if (vm->state != SCENARIO_VM_STATE_RUNNABLE) {
        return vm->state;
    }

    while (executed < SCENARIO_VM_INSTRUCTION_BUDGET) {
        uint8_t opcode;

        if (!scenarioVm_HasBytes(vm, 1U)) {
            return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_PROGRAM_BOUNDS);
        }
        opcode = vm->bytecode[vm->programCounter];
        executed++;

        switch (opcode) {
        case SCENARIO_OPCODE_END:
            if (vm->loopDepth != 0U
                || vm->programCounter != (uint16_t)(vm->bytecodeLength - 1U)) {
                return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_INVALID_BYTECODE);
            }
            vm->state = SCENARIO_VM_STATE_STOPPED;
            return vm->state;

        case SCENARIO_OPCODE_CLEAR:
            RgbFramebuffer_Clear(vm->framebuffer);
            vm->programCounter++;
            break;

        case SCENARIO_OPCODE_FILL:
            if (!scenarioVm_HasBytes(vm, 4U)) {
                return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_PROGRAM_BOUNDS);
            }
            {
                RgbColor_TypeDef color = {
                    vm->bytecode[vm->programCounter + 1U],
                    vm->bytecode[vm->programCounter + 2U],
                    vm->bytecode[vm->programCounter + 3U]
                };
                RgbFramebuffer_Fill(vm->framebuffer, color);
            }
            vm->programCounter += 4U;
            break;

        case SCENARIO_OPCODE_SET_PIXEL:
            if (!scenarioVm_HasBytes(vm, 5U)) {
                return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_PROGRAM_BOUNDS);
            }
            {
                uint8_t index = vm->bytecode[vm->programCounter + 1U];
                RgbColor_TypeDef color = {
                    vm->bytecode[vm->programCounter + 2U],
                    vm->bytecode[vm->programCounter + 3U],
                    vm->bytecode[vm->programCounter + 4U]
                };
                if (!RgbFramebuffer_SetPixel(vm->framebuffer, index, color)) {
                    return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_PIXEL_INDEX);
                }
            }
            vm->programCounter += 5U;
            break;

        case SCENARIO_OPCODE_SHOW:
            {
                ScenarioFrameResult_TypeDef result;

                if (vm->transport.isBusy(vm->transport.context)) {
                    return vm->state;
                }
                scenarioVm_PrepareFrame(vm);
                result = vm->transport.startFrame(vm->transport.context,
                                                  &vm->transmitFramebuffer);
                if (result == SCENARIO_FRAME_RESULT_BUSY
                    || result == SCENARIO_FRAME_RESULT_TRANSFER_RECOVERY) {
                    return vm->state;
                }
                if (result == SCENARIO_FRAME_RESULT_CLOCK_ERROR) {
                    vm->state = SCENARIO_VM_STATE_OUTPUT_UNAVAILABLE;
                    return vm->state;
                }
                if (result != SCENARIO_FRAME_RESULT_OK) {
                    return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_TRANSPORT);
                }
                vm->programCounter++;
                vm->state = SCENARIO_VM_STATE_WAITING_FRAME;
                return vm->state;
            }

        case SCENARIO_OPCODE_WAIT:
            if (!scenarioVm_HasBytes(vm, 3U)) {
                return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_PROGRAM_BOUNDS);
            }
            vm->waitDurationMs = scenarioVm_ReadU16(
                &vm->bytecode[vm->programCounter + 1U]);
            vm->waitStartMs = nowMs;
            vm->programCounter += 3U;
            vm->state = SCENARIO_VM_STATE_WAITING_TIME;
            return vm->state;

        case SCENARIO_OPCODE_SHIFT:
            if (!scenarioVm_HasBytes(vm, 2U)) {
                return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_PROGRAM_BOUNDS);
            }
            {
                uint8_t direction = vm->bytecode[vm->programCounter + 1U];
                uint16_t index;

                if (direction == 0U) {
                    for (index = 0U; index + 1U < vm->framebuffer->pixelCount;
                         index++) {
                        vm->framebuffer->pixels[index]
                            = vm->framebuffer->pixels[index + 1U];
                    }
                    vm->framebuffer->pixels[vm->framebuffer->pixelCount - 1U]
                        = (RgbColor_TypeDef){ 0U, 0U, 0U };
                } else if (direction == 1U) {
                    for (index = vm->framebuffer->pixelCount - 1U; index > 0U;
                         index--) {
                        vm->framebuffer->pixels[index]
                            = vm->framebuffer->pixels[index - 1U];
                    }
                    vm->framebuffer->pixels[0]
                        = (RgbColor_TypeDef){ 0U, 0U, 0U };
                } else {
                    return scenarioVm_Fail(vm,
                                           SCENARIO_VM_ERROR_INVALID_BYTECODE);
                }
            }
            vm->programCounter += 2U;
            break;

        case SCENARIO_OPCODE_LOOP:
            if (!scenarioVm_HasBytes(vm, 2U)) {
                return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_PROGRAM_BOUNDS);
            }
            if (vm->loopDepth >= SCENARIO_VM_LOOP_DEPTH) {
                return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_LOOP_STACK);
            }
            vm->loops[vm->loopDepth].bodyOffset
                = (uint16_t)(vm->programCounter + 2U);
            vm->loops[vm->loopDepth].remaining
                = vm->bytecode[vm->programCounter + 1U];
            vm->loopDepth++;
            vm->programCounter += 2U;
            break;

        case SCENARIO_OPCODE_END_LOOP:
            if (vm->loopDepth == 0U) {
                return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_LOOP_STACK);
            }
            {
                ScenarioVmLoop_TypeDef *loop = &vm->loops[vm->loopDepth - 1U];

                if (loop->remaining == 0U) {
                    vm->programCounter = loop->bodyOffset;
                } else if (loop->remaining > 1U) {
                    loop->remaining--;
                    vm->programCounter = loop->bodyOffset;
                } else {
                    vm->loopDepth--;
                    vm->programCounter++;
                }
            }
            break;

        case SCENARIO_OPCODE_BRIGHTNESS:
            if (!scenarioVm_HasBytes(vm, 2U)) {
                return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_PROGRAM_BOUNDS);
            }
            vm->brightness = vm->bytecode[vm->programCounter + 1U];
            vm->programCounter += 2U;
            break;

        default:
            return scenarioVm_Fail(vm, SCENARIO_VM_ERROR_INVALID_BYTECODE);
        }
    }

    return vm->state;
}
