# Xmas Illumination firmware build
# Copyright (C) 2026 Dmitry Slobodchikov
# SPDX-License-Identifier: GPL-3.0-or-later

.DEFAULT_GOAL := all
TARGET := xmas_illumination
NOR_PROFILE ?= readonly
BUILD_DIR := build
ifneq ($(filter readonly library show-provision update provision recovery,$(NOR_PROFILE)),$(NOR_PROFILE))
$(error NOR_PROFILE must be readonly, library, show-provision, update, provision or recovery)
endif
ifneq ($(words $(NOR_PROFILE)),1)
$(error Select exactly one NOR_PROFILE)
endif
ifneq ($(NOR_PROFILE),readonly)
BUILD_DIR := build/$(NOR_PROFILE)
endif

W5500_HTTP ?= 0
ifeq ($(W5500_HTTP),1)
W5500_DHCP ?= 1
ifneq ($(W5500_DHCP),1)
$(error W5500_HTTP requires W5500_DHCP)
endif
else ifneq ($(W5500_HTTP),0)
$(error W5500_HTTP must be 0 or 1)
endif
W5500_DHCP ?= 0
ifeq ($(W5500_DHCP),1)
W5500_PROBE ?= 1
ifneq ($(W5500_PROBE),1)
$(error W5500_DHCP requires W5500_PROBE)
endif
else ifneq ($(W5500_DHCP),0)
$(error W5500_DHCP must be 0 or 1)
endif
W5500_PROBE ?= 0
ifeq ($(W5500_PROBE),1)
ifneq ($(NOR_PROFILE),library)
$(error W5500_PROBE=1 requires NOR_PROFILE=library)
endif
BUILD_DIR := build/library-w5500
ifeq ($(W5500_DHCP),1)
BUILD_DIR := build/library-dhcp
ifeq ($(W5500_HTTP),1)
BUILD_DIR := build/library-http
endif
endif
else ifneq ($(W5500_PROBE),0)
$(error W5500_PROBE must be 0 or 1)
endif

# Physical WS2812 chain length. Scenario images always address 20 pixels;
# a 256-pixel HTTP build keeps pixels 20-255 black.
WS2812_PIXELS ?= 20
ifeq ($(WS2812_PIXELS),256)
ifneq ($(W5500_HTTP),1)
$(error WS2812_PIXELS=256 requires W5500_HTTP=1)
endif
BUILD_DIR := build/library-http-256
else ifneq ($(WS2812_PIXELS),20)
$(error WS2812_PIXELS must be 20 or 256)
endif

# Native full-strip shows 9 and 10 are not part of the firmware by default.
# The sources stay host-tested; NATIVE_SHOWS=1 relinks them for evaluation only.
NATIVE_SHOWS ?= 0
ifeq ($(NATIVE_SHOWS),1)
ifneq ($(WS2812_PIXELS),256)
$(error NATIVE_SHOWS=1 requires WS2812_PIXELS=256)
endif
BUILD_DIR := build/library-http-256-native
else ifneq ($(NATIVE_SHOWS),0)
$(error NATIVE_SHOWS must be 0 or 1)
endif

PREFIX ?= arm-none-eabi-
CC := $(PREFIX)gcc
AS := $(PREFIX)gcc -x assembler-with-cpp
OBJCOPY := $(PREFIX)objcopy
SIZE := $(PREFIX)size
HOST_CC ?= cc
PYTHON ?= python3

KERNEL := Drivers/FreeRTOS-Kernel
KERNEL_PORT := $(KERNEL)/portable/GCC/ARM_CM3
CPUFLAGS := -mcpu=cortex-m3 -mthumb -DSTM32F103xE
PIXEL_FLAGS := -DFRAMEBUFFER_MAX_PIXELS=20U
ifeq ($(WS2812_PIXELS),256)
PIXEL_FLAGS := -DFRAMEBUFFER_MAX_PIXELS=256U -DBOARD_WS2812_PIXELS=256U
ifeq ($(NATIVE_SHOWS),1)
PIXEL_FLAGS += -DNATIVE_SHOW -I$(BUILD_DIR)
endif
endif
PLAYBACK_SOURCES := Core/Src/scenario_ws2812.c App/Src/framebuffer.c \
                    App/Src/scenario_image.c App/Src/scenario_vm.c \
                    App/Src/scenario_player.c App/Src/scenario_fallback.c
CFLAGS := $(CPUFLAGS) $(PIXEL_FLAGS) \
	-DHSE_VALUE=8000000U \
	-ICore/Inc \
	-I$(KERNEL)/include -I$(KERNEL_PORT) \
	-IApp/Inc \
	-IDrivers/CMSIS/Include \
	-IDrivers/CMSIS/Device/ST/STM32F1xx/Include \
	-std=c11 -Og -g3 -Wall -Wextra -Wpedantic \
	-ffunction-sections -fdata-sections -MMD -MP
ASFLAGS := $(CPUFLAGS) \
	-I Core/Inc \
	-I Drivers/CMSIS/Include \
	-I Drivers/CMSIS/Device/ST/STM32F1xx/Include
LINKER_SCRIPT := stm32f103retx_flash.ld
LDFLAGS := $(CPUFLAGS) -T$(LINKER_SCRIPT) \
	-specs=nano.specs -specs=nosys.specs \
	-Wl,--gc-sections -Wl,--no-warn-rwx-segments \
	-Wl,-Map=$(BUILD_DIR)/$(TARGET).map

NOR_UPDATE_SOURCES := App/Src/nor_audit.c App/Src/nor_install.c App/Src/nor_upload.c
# The default image has no mutation or EEPROM path.
C_SOURCES := Core/Src/main.c Core/Src/scheduler.c Core/Src/stm32f1xx_it.c \
             Core/Src/system_stm32f1xx.c Core/Src/watchdog.c App/Src/heartbeat.c \
             $(PLAYBACK_SOURCES) Core/Src/ws2812.c App/Src/ws2812_encoder.c \
             Core/Src/nor_spi1.c App/Src/w25q64.c App/Src/nor_loader.c App/Src/scenario_slot.c \
             Core/Src/upload_usart1.c Core/Src/xmup_control.c \
             App/Src/byte_queue.c App/Src/uart_baud.c App/Src/upload_protocol.c \
             $(KERNEL)/tasks.c $(KERNEL)/list.c $(KERNEL_PORT)/port.c
LIBRARY_SOURCES := Core/Src/show_control.c Core/Src/show_map.c \
                   App/Src/show_library.c App/Src/show_bank.c App/Src/show_image.c
SHOW_PLAN := $(BUILD_DIR)/show_plan.h
SHOW_PROVISION := Core/Src/show_provision.c App/Src/show_transfer.c
ifneq ($(filter library show-provision,$(NOR_PROFILE)),)
CFLAGS += -DNOR_LIBRARY_PROFILE -fstack-usage
C_SOURCES += $(LIBRARY_SOURCES)
ifeq ($(W5500_PROBE),1)
CFLAGS += -DW5500_PROBE
C_SOURCES += Core/Src/w5500_probe.c
ifeq ($(W5500_DHCP),1)
ifeq ($(W5500_HTTP),1)
CFLAGS += -DW5500_HTTP
C_SOURCES += Core/Src/ssd1315.c Core/Src/ssd1315_bus.c
C_SOURCES += Core/Src/w5500_http.c App/Src/http_api.c App/Src/strip_test.c App/Src/strip_control.c Core/Src/w5500_ntp.c App/Src/ntp_client.c
endif
CFLAGS += -DW5500_DHCP
C_SOURCES += Core/Src/w5500_dhcp.c App/Src/dhcp_client.c
endif
ifeq ($(NATIVE_SHOWS),1)
C_SOURCES += App/Src/mist_smooth.c App/Src/rainbow_smooth.c App/Src/native_show.c
$(BUILD_DIR)/Core/Src/scenario_ws2812.o: $(BUILD_DIR)/mist_profile.h
endif
endif
ifeq ($(NOR_PROFILE),show-provision)
CFLAGS += -DNOR_SHOW_PROVISION -I$(BUILD_DIR)
C_SOURCES += $(SHOW_PROVISION) Core/Src/xmup_epoch.c
$(BUILD_DIR)/Core/Src/nor_spi1.o: $(SHOW_PLAN)
endif
else ifneq ($(NOR_PROFILE),readonly)
CFLAGS += -DNOR_UPDATE_PROFILE -fstack-usage
ifeq ($(NOR_PROFILE),provision)
CFLAGS += -DNOR_FIRST_INSTALL
endif
ifeq ($(NOR_PROFILE),recovery)
CFLAGS += -DNOR_REPAIR_PROFILE
C_SOURCES += App/Src/nor_repair.c
endif
C_SOURCES += Core/Src/xmup_epoch.c App/Src/nor_writer.c $(NOR_UPDATE_SOURCES)
endif
ASM_SOURCES := startup_stm32f103xe.s
C_OBJECTS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SOURCES))
ASM_OBJECTS := $(patsubst %.s,$(BUILD_DIR)/%.o,$(ASM_SOURCES))
OBJECTS := $(C_OBJECTS) $(ASM_OBJECTS)
# Compile inactive drivers too, but never add them to the firmware link list.
CORE_OBJECTS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(wildcard Core/Src/*.c))
NOR_UPDATE_OBJECTS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(NOR_UPDATE_SOURCES))
WRITER_OBJECT := $(BUILD_DIR)/App/Src/nor_writer.o
SHOW_OBJECTS := $(BUILD_DIR)/App/Src/show_image.o $(BUILD_DIR)/App/Src/show_bank.o \
                $(BUILD_DIR)/App/Src/show_library.o $(BUILD_DIR)/App/Src/show_transfer.o
DEPFILES := $(sort $(SHOW_OBJECTS:.o=.d) $(C_OBJECTS:.o=.d) $(CORE_OBJECTS:.o=.d) $(WRITER_OBJECT:.o=.d) $(NOR_UPDATE_OBJECTS:.o=.d))

HOST_TEST_DIR := $(BUILD_DIR)/Tests
HOST_TEST_CFLAGS := -IApp/Inc -std=c11 -O0 -g3 -Wall -Wextra -Wpedantic
UPLOAD_SIMULATOR := $(HOST_TEST_DIR)/upload_device_sim
NOR_SIMULATOR := $(HOST_TEST_DIR)/nor_upload_sim
HOST_TESTS := \
	$(HOST_TEST_DIR)/test_ssd1315 \
	$(HOST_TEST_DIR)/test_w5500_probe \
	$(HOST_TEST_DIR)/test_w5500_dhcp \
	$(HOST_TEST_DIR)/test_w5500_ntp \
	$(HOST_TEST_DIR)/test_w5500_http \
	$(HOST_TEST_DIR)/test_ret6_nor \
	$(HOST_TEST_DIR)/test_ret6_recovery \
	$(HOST_TEST_DIR)/test_spi1_recovery \
	$(HOST_TEST_DIR)/test_spi1_update \
	$(HOST_TEST_DIR)/test_spi1_provision \
	$(HOST_TEST_DIR)/test_nor_writer \
	$(HOST_TEST_DIR)/test_nor_loader \
	$(HOST_TEST_DIR)/test_nor_spi1 \
	$(HOST_TEST_DIR)/test_w25q64 \
	$(HOST_TEST_DIR)/test_button \
	$(HOST_TEST_DIR)/test_byte_queue_uart_baud \
	$(HOST_TEST_DIR)/test_eeprom \
	$(HOST_TEST_DIR)/test_framebuffer \
	$(HOST_TEST_DIR)/test_heartbeat \
	$(HOST_TEST_DIR)/test_mist_scenario \
	$(HOST_TEST_DIR)/test_native_show \
	$(HOST_TEST_DIR)/test_scenario_slot \
	$(HOST_TEST_DIR)/test_scenario_image \
	$(HOST_TEST_DIR)/test_scenario_loader \
	$(HOST_TEST_DIR)/test_scenario_player \
	$(HOST_TEST_DIR)/test_scenario_updater \
	$(HOST_TEST_DIR)/test_scenario_vm \
	$(HOST_TEST_DIR)/test_upload_command \
	$(HOST_TEST_DIR)/test_upload_lifecycle \
	$(HOST_TEST_DIR)/test_upload_protocol \
	$(HOST_TEST_DIR)/test_upload_service \
	$(HOST_TEST_DIR)/test_upload_service_update \
	$(HOST_TEST_DIR)/test_ret6_playback \
	$(HOST_TEST_DIR)/test_xmup_control \
	$(HOST_TEST_DIR)/test_ws2812_encoder

.PHONY: all clean size test check-firmware check-core check-writer check-show

all: $(BUILD_DIR)/$(TARGET).hex check-firmware check-core check-writer check-show

$(SHOW_PLAN): tools/show_plan.py tools/scenario_compiler.py $(wildcard scenarios/*.asm)
	@mkdir -p $(@D)
	$(PYTHON) tools/show_plan.py $@

ifeq ($(NATIVE_SHOWS),1)
# Transmitted levels of the verified A4 scenarios/mist.asm, shared with the SRAM test.
$(BUILD_DIR)/mist_profile.h: scenarios/mist.asm tools/scenario_compiler.py Tests/mist_sram.py
	@mkdir -p $(@D)
	$(PYTHON) Tests/mist_sram.py code $(@D)
endif

# Compile all models; only show-provision links staging.
check-show: $(SHOW_OBJECTS)
$(SHOW_OBJECTS): Makefile

# Compile the portable mutation driver for ARM, never link it into the read-only ELF.
check-writer: $(WRITER_OBJECT) $(NOR_UPDATE_OBJECTS)

check-core: $(CORE_OBJECTS)

check-firmware: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).bin
	$(PYTHON) Tests/check_ret6_firmware.py $(PREFIX)nm $^ $(BUILD_DIR)/$(KERNEL_PORT)/port.o $(NOR_PROFILE) $(W5500_PROBE) $(W5500_DHCP) $(W5500_HTTP)

$(BUILD_DIR)/$(TARGET).elf: $(OBJECTS) $(LINKER_SCRIPT)
	@mkdir -p $(@D)
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@
	$(SIZE) $@

$(BUILD_DIR)/$(TARGET).hex: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD_DIR)/$(TARGET).bin: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(sort $(OBJECTS) $(CORE_OBJECTS) $(WRITER_OBJECT) $(NOR_UPDATE_OBJECTS)): Makefile

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.s
	@mkdir -p $(@D)
	$(AS) $(ASFLAGS) -c $< -o $@

size: $(BUILD_DIR)/$(TARGET).elf
	$(SIZE) $<

# The test includes show_image.c to inspect the private validation cursors.
$(HOST_TEST_DIR)/test_show_image: Tests/test_show_image.c App/Src/show_image.c \
        App/Src/scenario_vm.c App/Src/scenario_image.c App/Src/framebuffer.c $(wildcard App/Inc/*.h)
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) $(filter-out App/Src/show_image.c,$(filter %.c,$^)) -o $@

$(HOST_TEST_DIR)/test_show_library: Tests/test_show_library.c Tests/show_install_sim.c \
        Tests/show_install_sim.h App/Src/show_library.c \
        App/Src/show_transfer.c App/Src/upload_protocol.c \
        App/Src/scenario_player.c App/Src/byte_queue.c
$(HOST_TEST_DIR)/test_show_bank: Tests/test_show_bank.c
$(HOST_TEST_DIR)/test_show_bank $(HOST_TEST_DIR)/test_show_library: \
        App/Src/show_bank_playback.h App/Src/show_bank.c App/Src/show_image.c \
        App/Src/scenario_slot.c App/Src/scenario_vm.c App/Src/scenario_image.c \
        App/Src/framebuffer.c $(wildcard App/Inc/*.h)
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) $(filter %.c,$^) -o $@

# A separate translation unit keeps the stalled SPI2 fake independent of SPI1.
$(HOST_TEST_DIR)/w5500_stalled.o: Core/Src/w5500_probe.c Core/Inc/w5500_probe.h \
        Core/Inc/board_config.h Tests/Fakes/Spi2/stm32f1xx.h
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes/Spi2 -ICore/Inc $(HOST_TEST_CFLAGS) -c $< -o $@

$(HOST_TEST_DIR)/test_ret6_library: $(HOST_TEST_DIR)/w5500_stalled.o
$(HOST_TEST_DIR)/test_ret6_provision: HOST_TEST_CFLAGS += -DNOR_SHOW_PROVISION -I$(BUILD_DIR)
$(HOST_TEST_DIR)/test_ret6_provision: $(SHOW_PROVISION) $(SHOW_PLAN)
$(HOST_TEST_DIR)/test_ret6_provision $(HOST_TEST_DIR)/test_ret6_library: Tests/test_ret6_library.c $(LIBRARY_SOURCES) \
        Core/Src/xmup_control.c Core/Src/nor_spi1.c $(PLAYBACK_SOURCES) \
        App/Src/nor_loader.c App/Src/scenario_slot.c App/Src/w25q64.c App/Src/upload_protocol.c \
        Tests/Fakes/Spi1/board_config.h $(wildcard App/Inc/*.h Core/Inc/*.h)
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes/Spi1 -ICore/Inc $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) \
		-DNOR_LIBRARY_PROFILE $(filter %.c %.o,$^) -o $@

test: $(HOST_TEST_DIR)/test_ret6_provision $(HOST_TEST_DIR)/test_ret6_library $(HOST_TESTS) $(UPLOAD_SIMULATOR) $(NOR_SIMULATOR) $(HOST_TEST_DIR)/test_show_image \
        $(HOST_TEST_DIR)/test_show_bank $(HOST_TEST_DIR)/test_show_library
	@set -e; for test_binary in $(HOST_TESTS); do \
		echo "Running $$test_binary"; \
		$$test_binary; \
	done
	$(PYTHON) Tests/check_show_image.py $(HOST_TEST_DIR)/test_show_image
	$(PYTHON) Tests/check_show_bank.py $(HOST_TEST_DIR)/test_show_bank $(HOST_TEST_DIR)/test_show_library $(HOST_TEST_DIR)/test_ret6_library
	$(PYTHON) Tests/test_show_provision.py $(HOST_TEST_DIR)/test_ret6_provision
	$(PYTHON) Tests/test_show_transfer.py $(HOST_TEST_DIR)/test_show_library
	@echo "Running Tests/test_show_image_v2_vectors.py"
	$(PYTHON) Tests/test_show_image_v2_vectors.py
	@echo "Running Tests/test_show_image_v2_tools.py"
	$(PYTHON) Tests/test_show_image_v2_tools.py
	@echo "Running Tests/test_scenario_compiler.py"
	$(PYTHON) Tests/test_scenario_compiler.py
	@echo "Running Tests/test_scenario_disassembler.py"
	$(PYTHON) Tests/test_scenario_disassembler.py
	@echo "Running Tests/test_scenario_examples.py"
	$(PYTHON) Tests/test_scenario_examples.py
	@echo "Running Tests/test_scenario_uploader.py"
	$(PYTHON) Tests/test_scenario_uploader.py
	@echo "Running Tests/test_scenario_uploader_pty.py"
	$(PYTHON) Tests/test_scenario_uploader_pty.py
	@echo "Running Tests/test_nor_upload_pty.py"
	NOR_SIMULATOR=$(NOR_SIMULATOR) $(PYTHON) Tests/test_nor_upload_pty.py
	NOR_SIMULATOR=$(NOR_SIMULATOR) $(PYTHON) Tests/test_nor_repair_pty.py

$(NOR_SIMULATOR): HOST_TEST_CFLAGS += -DNOR_REPAIR_PROFILE
$(NOR_SIMULATOR): App/Src/nor_repair.c Tests/nor_upload_sim.c $(NOR_UPDATE_SOURCES) App/Src/nor_writer.c \
        App/Src/nor_loader.c App/Src/scenario_slot.c App/Src/w25q64.c App/Src/upload_protocol.c \
        $(filter App/%,$(PLAYBACK_SOURCES)) $(wildcard App/Inc/*.h)
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) -D_DEFAULT_SOURCE $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_nor_writer: Tests/test_nor_writer.c App/Src/nor_writer.c App/Src/w25q64.c \
        App/Inc/nor_writer.h App/Inc/scenario_slot.h App/Inc/scenario_image.h App/Inc/w25q64.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_nor_loader: Tests/test_nor_loader.c App/Src/nor_loader.c \
        App/Src/w25q64.c App/Src/scenario_slot.c App/Src/scenario_image.c \
        App/Inc/nor_loader.h App/Inc/w25q64.h App/Inc/scenario_slot.h App/Inc/scenario_image.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_ssd1315: Tests/test_ssd1315.c Core/Src/ssd1315.c Core/Inc/ssd1315.h \
        Core/Inc/ssd1315_bus.h Core/Src/ssd1315_fonts.inc Core/Src/ssd1315_bus.c \
        Tests/Fakes/I2c1/stm32f1xx.h Core/Inc/board_config.h
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes/I2c1 -ICore/Inc $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) -DNOR_LIBRARY_PROFILE -DW5500_HTTP $< -o $@

$(HOST_TEST_DIR)/test_w5500_ntp $(HOST_TEST_DIR)/test_w5500_http: App/Src/strip_test.c App/Inc/strip_test.h \
        App/Src/strip_control.c App/Inc/strip_control.h App/Inc/show_library.h App/Src/framebuffer.c App/Inc/framebuffer.h \
        App/Src/scenario_image.c App/Inc/scenario_image.h

$(HOST_TEST_DIR)/test_w5500_ntp: Tests/test_w5500_ntp.c Core/Src/w5500_ntp.c \
        App/Src/ntp_client.c App/Inc/ntp_client.h Core/Inc/w5500_ntp.h Core/Inc/w5500_dhcp.h \
        App/Src/http_api.c App/Inc/http_api.h
	@mkdir -p $(@D)
	$(HOST_CC) -ICore/Inc $(HOST_TEST_CFLAGS) $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_w5500_http: Tests/test_w5500_http.c Core/Src/w5500_http.c \
        App/Src/ntp_client.c App/Inc/ntp_client.h App/Src/http_api.c App/Inc/http_api.h \
        Core/Inc/w5500_http.h Core/Inc/w5500_dhcp.h Core/Inc/ws2812.h
	@mkdir -p $(@D)
	$(HOST_CC) -ICore/Inc $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_w5500_dhcp: Tests/test_w5500_dhcp.c Core/Src/w5500_probe.c \
        Core/Src/w5500_dhcp.c App/Src/dhcp_client.c Core/Inc/w5500_probe.h \
        Core/Inc/w5500_dhcp.h App/Inc/dhcp_client.h Core/Inc/board_config.h Tests/Fakes/Spi2/stm32f1xx.h
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes/Spi2 -ICore/Inc $(HOST_TEST_CFLAGS) -DW5500_DHCP $< App/Src/dhcp_client.c -o $@

$(HOST_TEST_DIR)/test_w5500_probe: Tests/test_w5500_probe.c Core/Src/w5500_probe.c \
        Core/Inc/w5500_probe.h Core/Inc/board_config.h Tests/Fakes/Spi2/stm32f1xx.h
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes/Spi2 -ICore/Inc $(HOST_TEST_CFLAGS) $< -o $@

$(HOST_TEST_DIR)/test_spi1_provision: HOST_TEST_CFLAGS += -DNOR_FIRST_INSTALL
$(HOST_TEST_DIR)/test_spi1_recovery: HOST_TEST_CFLAGS += -DNOR_REPAIR_PROFILE
$(HOST_TEST_DIR)/test_spi1_update $(HOST_TEST_DIR)/test_spi1_provision $(HOST_TEST_DIR)/test_spi1_recovery: \
        Tests/test_spi1_policy.c Core/Src/nor_spi1.c Tests/Fakes/Spi1/board_config.h \
        Core/Inc/nor_spi1.h $(wildcard App/Inc/*.h)
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes/Spi1 -ICore/Inc $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) \
		-DNOR_UPDATE_PROFILE $< -o $@

$(HOST_TEST_DIR)/test_ret6_nor: HOST_TEST_CFLAGS += -DNOR_FIRST_INSTALL
$(HOST_TEST_DIR)/test_ret6_recovery: HOST_TEST_CFLAGS += -DNOR_REPAIR_PROFILE
$(HOST_TEST_DIR)/test_ret6_recovery: App/Src/nor_repair.c
$(HOST_TEST_DIR)/test_ret6_nor $(HOST_TEST_DIR)/test_ret6_recovery: Tests/test_ret6_nor.c Core/Src/xmup_control.c Core/Src/xmup_epoch.c \
        Core/Src/nor_spi1.c $(PLAYBACK_SOURCES) $(NOR_UPDATE_SOURCES) App/Src/nor_writer.c \
        App/Src/nor_loader.c App/Src/scenario_slot.c App/Src/w25q64.c App/Src/upload_protocol.c \
        Tests/Fakes/Spi1/board_config.h $(wildcard App/Inc/*.h Core/Inc/*.h)
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes/Spi1 -ICore/Inc $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) \
		-DNOR_UPDATE_PROFILE $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_nor_spi1: Tests/test_nor_spi1.c Core/Src/nor_spi1.c App/Src/w25q64.c \
        Tests/Fakes/Spi1/board_config.h Core/Inc/nor_spi1.h App/Inc/w25q64.h
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes/Spi1 -ICore/Inc $(HOST_TEST_CFLAGS) $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_w25q64: Tests/test_w25q64.c App/Src/w25q64.c App/Inc/w25q64.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_button: Tests/test_button.c App/Src/button.c App/Inc/button.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_button.c App/Src/button.c -o $@

$(HOST_TEST_DIR)/test_byte_queue_uart_baud: \
		Tests/test_byte_queue_uart_baud.c App/Src/byte_queue.c \
		App/Src/uart_baud.c App/Inc/byte_queue.h App/Inc/uart_baud.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_byte_queue_uart_baud.c \
		App/Src/byte_queue.c App/Src/uart_baud.c -o $@

$(HOST_TEST_DIR)/test_eeprom: Tests/test_eeprom.c App/Src/eeprom.c App/Inc/eeprom.h App/Inc/storage.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_eeprom.c App/Src/eeprom.c -o $@

$(HOST_TEST_DIR)/test_framebuffer: Tests/test_framebuffer.c App/Src/framebuffer.c App/Src/effects.c
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_framebuffer.c App/Src/framebuffer.c App/Src/effects.c -o $@

$(HOST_TEST_DIR)/test_heartbeat: Tests/test_heartbeat.c App/Src/heartbeat.c App/Inc/heartbeat.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_heartbeat.c App/Src/heartbeat.c -o $@

$(HOST_TEST_DIR)/mist_bytecode.h: scenarios/mist.asm \
		Tests/generate_scenario_header.py tools/scenario_compiler.py
	@mkdir -p $(@D)
	$(PYTHON) Tests/generate_scenario_header.py scenarios/mist.asm \
		mistBytecode $@

$(HOST_TEST_DIR)/test_mist_scenario: Tests/test_mist_scenario.c \
		$(HOST_TEST_DIR)/mist_bytecode.h App/Src/scenario_vm.c \
		App/Src/scenario_image.c App/Src/framebuffer.c
	@mkdir -p $(@D)
	$(HOST_CC) -I$(HOST_TEST_DIR) $(HOST_TEST_CFLAGS) \
		Tests/test_mist_scenario.c App/Src/scenario_vm.c \
		App/Src/scenario_image.c App/Src/framebuffer.c -o $@

$(HOST_TEST_DIR)/mist_profile.h: scenarios/mist.asm tools/scenario_compiler.py Tests/mist_sram.py
	@mkdir -p $(@D)
	$(PYTHON) Tests/mist_sram.py code $(@D)

# The 256-pixel native show and its HTTP selection; independent of PIXEL_FLAGS.
$(HOST_TEST_DIR)/test_native_show: Tests/test_native_show.c App/Src/native_show.c App/Src/mist_smooth.c \
        App/Src/rainbow_smooth.c \
        App/Src/strip_control.c App/Src/strip_test.c App/Src/http_api.c App/Src/ntp_client.c \
        App/Src/framebuffer.c App/Src/scenario_image.c $(HOST_TEST_DIR)/mist_profile.h $(wildcard App/Inc/*.h)
	@mkdir -p $(@D)
	$(HOST_CC) -I$(HOST_TEST_DIR) $(HOST_TEST_CFLAGS) -DFRAMEBUFFER_MAX_PIXELS=256U -DNATIVE_SHOW \
		$(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_scenario_slot: Tests/test_scenario_slot.c App/Src/scenario_slot.c \
        App/Src/scenario_image.c App/Inc/scenario_slot.h App/Inc/scenario_image.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_scenario_image: Tests/test_scenario_image.c \
		App/Src/scenario_image.c App/Inc/scenario_image.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_scenario_image.c \
		App/Src/scenario_image.c -o $@

$(HOST_TEST_DIR)/test_scenario_loader: Tests/test_scenario_loader.c \
		App/Src/scenario_loader.c App/Src/scenario_image.c \
		App/Inc/scenario_loader.h App/Inc/scenario_image.h App/Inc/storage.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_scenario_loader.c \
		App/Src/scenario_loader.c App/Src/scenario_image.c -o $@

$(HOST_TEST_DIR)/test_scenario_player: Tests/test_scenario_player.c \
		App/Src/scenario_player.c App/Src/scenario_vm.c \
		App/Src/scenario_image.c App/Src/framebuffer.c
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_scenario_player.c \
		App/Src/scenario_player.c App/Src/scenario_vm.c \
		App/Src/scenario_image.c App/Src/framebuffer.c -o $@

$(HOST_TEST_DIR)/test_scenario_updater: Tests/test_scenario_updater.c \
		App/Src/scenario_updater.c App/Src/scenario_image.c \
		App/Inc/scenario_updater.h App/Inc/scenario_image.h App/Inc/storage.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_scenario_updater.c \
		App/Src/scenario_updater.c App/Src/scenario_image.c -o $@

$(HOST_TEST_DIR)/test_scenario_vm: Tests/test_scenario_vm.c \
		App/Src/scenario_vm.c App/Src/scenario_fallback.c \
		App/Src/scenario_image.c App/Src/framebuffer.c
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_scenario_vm.c \
		App/Src/scenario_vm.c App/Src/scenario_fallback.c \
		App/Src/scenario_image.c App/Src/framebuffer.c -o $@

$(HOST_TEST_DIR)/test_upload_command: Tests/test_upload_command.c \
		App/Src/upload_command.c App/Src/scenario_updater.c \
		App/Src/scenario_image.c App/Inc/upload_command.h \
		App/Inc/upload_protocol.h App/Inc/scenario_updater.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_upload_command.c \
		App/Src/upload_command.c App/Src/scenario_updater.c \
		App/Src/scenario_image.c -o $@

$(UPLOAD_SIMULATOR): Tests/upload_device_sim.c \
		App/Src/upload_protocol.c App/Src/upload_command.c \
		App/Src/scenario_updater.c App/Src/scenario_image.c
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) -D_DEFAULT_SOURCE \
		Tests/upload_device_sim.c App/Src/upload_protocol.c \
		App/Src/upload_command.c App/Src/scenario_updater.c \
		App/Src/scenario_image.c -o $@

$(HOST_TEST_DIR)/test_upload_lifecycle: Tests/test_upload_lifecycle.c \
		App/Src/upload_lifecycle.c App/Src/scenario_loader.c \
		App/Src/scenario_player.c App/Src/scenario_vm.c \
		App/Src/scenario_image.c App/Src/framebuffer.c
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_upload_lifecycle.c \
		App/Src/upload_lifecycle.c App/Src/scenario_loader.c \
		App/Src/scenario_player.c App/Src/scenario_vm.c \
		App/Src/scenario_image.c App/Src/framebuffer.c -o $@

$(HOST_TEST_DIR)/test_upload_protocol: Tests/test_upload_protocol.c \
		App/Src/upload_protocol.c App/Inc/upload_protocol.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_upload_protocol.c \
		App/Src/upload_protocol.c -o $@

$(HOST_TEST_DIR)/test_upload_service: Tests/test_upload_service.c \
		Core/Src/upload_service.c App/Src/upload_protocol.c \
		App/Src/upload_command.c App/Src/scenario_updater.c \
		App/Src/scenario_image.c
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes -ICore/Inc $(HOST_TEST_CFLAGS) \
		Tests/test_upload_service.c Core/Src/upload_service.c \
		App/Src/upload_protocol.c App/Src/upload_command.c \
		App/Src/scenario_updater.c App/Src/scenario_image.c -o $@

$(HOST_TEST_DIR)/test_upload_service_update: \
		Tests/test_upload_service_update.c Core/Src/upload_service.c \
		App/Src/upload_protocol.c App/Src/upload_command.c \
		App/Src/scenario_updater.c App/Src/scenario_image.c
	@mkdir -p $(@D)
	$(HOST_CC) -ITests/Fakes -ICore/Inc $(HOST_TEST_CFLAGS) \
		Tests/test_upload_service_update.c Core/Src/upload_service.c \
		App/Src/upload_protocol.c App/Src/upload_command.c \
		App/Src/scenario_updater.c App/Src/scenario_image.c -o $@

$(HOST_TEST_DIR)/test_xmup_control: Tests/test_xmup_control.c Core/Src/xmup_control.c \
        App/Src/upload_protocol.c $(wildcard App/Inc/*.h) Core/Inc/xmup_control.h \
        Core/Inc/upload_usart1.h Core/Inc/scenario_ws2812.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) -ICore/Inc $(filter %.c,$^) -o $@

$(HOST_TEST_DIR)/test_ret6_playback: Tests/test_ret6_playback.c $(PLAYBACK_SOURCES) \
        $(wildcard App/Inc/*.h) Core/Inc/scenario_ws2812.h Core/Inc/ws2812.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) -ICore/Inc \
		Tests/test_ret6_playback.c $(PLAYBACK_SOURCES) -o $@

$(HOST_TEST_DIR)/test_ws2812_encoder: Tests/test_ws2812_encoder.c \
		App/Src/ws2812_encoder.c App/Src/framebuffer.c
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_TEST_CFLAGS) Tests/test_ws2812_encoder.c \
		App/Src/ws2812_encoder.c App/Src/framebuffer.c -o $@

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPFILES)
