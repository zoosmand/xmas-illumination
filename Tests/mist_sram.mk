# Standalone RET6 RAM test only. No programming or serial commands.
override BUILD_DIR := build/mist-sram
override TARGET := slow_mist_ram
override PIXEL_FLAGS := -DFRAMEBUFFER_MAX_PIXELS=256U -DMIST_SRAM -I$(BUILD_DIR)
override LINKER_SCRIPT := $(BUILD_DIR)/mist.ld
override C_SOURCES = Core/Src/main.c Core/Src/scheduler.c Core/Src/stm32f1xx_it.c \
    Core/Src/system_stm32f1xx.c Core/Src/watchdog.c App/Src/heartbeat.c \
    Core/Src/ws2812.c App/Src/ws2812_encoder.c App/Src/mist_smooth.c App/Src/framebuffer.c \
    $(KERNEL)/tasks.c $(KERNEL)/list.c $(KERNEL_PORT)/port.c
include Makefile
.DEFAULT_GOAL := mist
.PHONY: mist
mist: $(BUILD_DIR)/$(TARGET).bin $(BUILD_DIR)/test_mist
	$(BUILD_DIR)/test_mist
	$(PYTHON) Tests/mist_sram.py check $(BUILD_DIR)

$(BUILD_DIR)/Core/Src/scheduler.o: $(BUILD_DIR)/mist_profile.h
$(BUILD_DIR)/mist_profile.h: $(BUILD_DIR)/mist_code.h
$(BUILD_DIR)/mist_code.h: scenarios/mist.asm tools/scenario_compiler.py Tests/mist_sram.py
	@mkdir -p $(@D)
	$(PYTHON) Tests/mist_sram.py code $(@D)

$(LINKER_SCRIPT): stm32f103retx_flash.ld Tests/mist_sram.py
	@mkdir -p $(@D)
	$(PYTHON) Tests/mist_sram.py link $(@D)

$(BUILD_DIR)/test_mist: Tests/test_mist_sram.c App/Src/scenario_vm.c App/Src/framebuffer.c \
    App/Src/scenario_image.c App/Src/mist_smooth.c $(BUILD_DIR)/mist_code.h $(BUILD_DIR)/mist_profile.h
	$(HOST_CC) $(HOST_TEST_CFLAGS) $(PIXEL_FLAGS) $(filter %.c,$^) -o $@
