# Xmas Illumination firmware build
# Copyright (C) 2026 Dmitry Slobodchikov
# SPDX-License-Identifier: GPL-3.0-or-later

TARGET := xmas_illumination
BUILD_DIR := build

PREFIX ?= arm-none-eabi-
CC := $(PREFIX)gcc
AS := $(PREFIX)gcc -x assembler-with-cpp
OBJCOPY := $(PREFIX)objcopy
SIZE := $(PREFIX)size

CPUFLAGS := -mcpu=cortex-m3 -mthumb
CFLAGS := $(CPUFLAGS) \
	-DSTM32F103xB \
	-DHSE_VALUE=8000000U \
	-ICore/Inc \
	-IApp/Inc \
	-IDrivers/CMSIS/Include \
	-IDrivers/CMSIS/Device/ST/STM32F1xx/Include \
	-std=c11 -Og -g3 -Wall -Wextra -Wpedantic \
	-ffunction-sections -fdata-sections -MMD -MP
ASFLAGS := $(CPUFLAGS) -x assembler-with-cpp \
	-DSTM32F103xB \
	-I Core/Inc \
	-I App/Inc \
	-I Drivers/CMSIS/Include \
	-I Drivers/CMSIS/Device/ST/STM32F1xx/Include
LDFLAGS := $(CPUFLAGS) -Tstm32f103c8tx_flash.ld \
	-specs=nano.specs -specs=nosys.specs \
	-Wl,--gc-sections -Wl,--no-warn-rwx-segments \
	-Wl,-Map=$(BUILD_DIR)/$(TARGET).map

C_SOURCES := $(wildcard Core/Src/*.c) $(wildcard App/Src/*.c)
ASM_SOURCES := startup_stm32f103xb.s
C_OBJECTS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SOURCES))
ASM_OBJECTS := $(patsubst %.s,$(BUILD_DIR)/%.o,$(ASM_SOURCES))
OBJECTS := $(C_OBJECTS) $(ASM_OBJECTS)
DEPFILES := $(C_OBJECTS:.o=.d)

.PHONY: all clean size

all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).hex $(BUILD_DIR)/$(TARGET).bin

$(BUILD_DIR)/$(TARGET).elf: $(OBJECTS) stm32f103c8tx_flash.ld
	@mkdir -p $(@D)
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@
	$(SIZE) $@

$(BUILD_DIR)/$(TARGET).hex: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD_DIR)/$(TARGET).bin: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(BUILD_DIR)/Core/Src/%.o: Core/Src/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/App/Src/%.o: App/Src/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.s
	@mkdir -p $(@D)
	$(AS) $(ASFLAGS) -c $< -o $@

size: $(BUILD_DIR)/$(TARGET).elf
	$(SIZE) $<

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPFILES)
