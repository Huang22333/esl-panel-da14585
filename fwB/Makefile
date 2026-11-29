# DA14585 电子价签固件 —— GCC 构建
#
# 不依赖 Keil / IAR。BLE 协议栈在芯片 ROM 里，无需任何预编译 .lib。
#
#   make            编译，产出 build/esl.hex + esl.bin
#   make clean      清理
#   make size       看体积
#
# 关键：GCC 版启动文件在 sdk/platform/arch/boot/GCC/，
#       ROM 符号表在 sdk/common_project_files/misc/da14585_symbols.lds。

# ---------- 路径 ----------
SDK      ?= ../sdk6024/DA145xx_SDK/6.0.24.1464
INC_PATHS ?= ../docs/reference/inc_paths.txt
ifeq ($(MODE),central)
BUILD    ?= build-central
# 防止不同模式共用对象文件或覆盖对方的镜像。
ifeq ($(filter $(abspath $(BUILD)),$(CURDIR)/build-central $(CURDIR)/build-central-tile),)
$(error MODE=central requires BUILD=build-central or build-central-tile)
endif
C_DEPS = -MMD -MP
else
BUILD    ?= build
ifneq ($(filter $(abspath $(BUILD)),$(CURDIR)/build-central $(CURDIR)/build-central-tile),)
$(error A Central build directory requires MODE=central)
endif
endif
.DEFAULT_GOAL := all

CROSS    ?= arm-none-eabi-
CC        = $(CROSS)gcc
OBJCOPY   = $(CROSS)objcopy
OBJDUMP   = $(CROSS)objdump
SIZE      = $(CROSS)size

TARGET    = esl

# ---------- 源文件 ----------
# 只保留 DA14585 分支，DA14531/535 的源文件必须排除（会重复定义）
SDK_SRC  = $(SDK)/sdk/platform/arch/boot/system_DA14585_586.c
SDK_SRC += $(SDK)/sdk/platform/arch/main/arch_system.c
SDK_SRC += $(SDK)/sdk/platform/driver/syscntl/syscntl.c
SDK_SRC += $(SDK)/sdk/platform/driver/gpio/gpio.c
SDK_SRC += $(SDK)/sdk/platform/driver/uart/uart.c
SDK_SRC += $(SDK)/sdk/platform/driver/hw_otpc/hw_otpc_58x.c
SDK_SRC += $(SDK)/sdk/platform/driver/spi/spi_58x.c
SDK_SRC += $(SDK)/sdk/platform/driver/dma/dma.c
SDK_SRC += $(SDK)/sdk/platform/driver/spi_flash/spi_flash.c

ASM_SRC  = $(SDK)/sdk/platform/arch/boot/GCC/startup_DA14585_586.S
ASM_SRC += $(SDK)/sdk/platform/arch/boot/GCC/ivtable_DA14585_586.S

APP_SRC  = src/main.c
APP_SRC += src/board.c
APP_SRC += src/st7789.c
APP_SRC += src/uart_proto.c
APP_SRC += src/exceptions.c
APP_SRC += src/crt0.c
APP_SRC += src/arch_asm_gcc.c
APP_SRC += src/console.c

ifeq ($(MODE),central)
include Makefile.central
endif

ALL_C    = $(SDK_SRC) $(APP_SRC)
OBJS     = $(patsubst %.c,$(BUILD)/%.o,$(notdir $(ALL_C))) \
           $(BUILD)/startup_DA14585_586.o \
           $(BUILD)/ivtable_DA14585_586.o \
           $(BUILD)/uart_utils.o

# 源文件名一律唯一（SDK 里没有重名 .c），所以可以扁平化到 build/ 下。
# 用 vpath 告诉 make 去哪些目录找这些源文件。
vpath %.c src
vpath %.c $(SDK)/sdk/platform/arch/boot
vpath %.c $(SDK)/sdk/platform/arch/main
vpath %.c $(SDK)/sdk/platform/driver/syscntl
vpath %.c $(SDK)/sdk/platform/driver/gpio
vpath %.c $(SDK)/sdk/platform/driver/uart
vpath %.c $(SDK)/sdk/platform/driver/hw_otpc
vpath %.c $(SDK)/sdk/platform/driver/spi
vpath %.c $(SDK)/sdk/platform/driver/dma
vpath %.c $(SDK)/sdk/platform/driver/spi_flash
vpath %.S $(SDK)/sdk/platform/arch/boot/GCC

# ---------- 头文件路径 ----------
INC  = -I src
INC += -I config
INC += -I $(SDK)/sdk/platform/include
INC += -I $(SDK)/sdk/platform/include/CMSIS/5.9.0/CMSIS/Core/Include
INC += -I $(SDK)/sdk/platform/arch
INC += -I $(SDK)/sdk/platform/arch/boot
INC += -I $(SDK)/sdk/platform/arch/compiler
INC += -I $(SDK)/sdk/platform/arch/compiler/GCC
INC += -I $(SDK)/sdk/platform/arch/ll
INC += -I $(SDK)/sdk/platform/arch/main
INC += -I $(SDK)/sdk/platform/core_modules/arch_console
INC += -I $(SDK)/sdk/platform/core_modules/common/api
INC += -I $(SDK)/sdk/platform/core_modules/dbg/api
INC += -I $(SDK)/sdk/platform/core_modules/ke/api
INC += -I $(SDK)/sdk/platform/core_modules/nvds/api
INC += -I $(SDK)/sdk/platform/core_modules/gtl/api
INC += -I $(SDK)/sdk/platform/core_modules/gtl/src
INC += -I $(SDK)/sdk/platform/core_modules/h4tl/api
INC += -I $(SDK)/sdk/platform/core_modules/crypto
INC += -I $(SDK)/sdk/platform/core_modules/rf/api
INC += -I $(SDK)/sdk/platform/core_modules/rwip/api
INC += -I $(SDK)/sdk/app_modules/api
INC += -I $(SDK)/sdk/ble_stack/rwble
INC += -I $(SDK)/sdk/ble_stack/rwble_hl
INC += -I $(SDK)/sdk/platform/driver/gpio
INC += -I $(SDK)/sdk/platform/driver/uart
INC += -I $(SDK)/sdk/platform/driver/syscntl
INC += -I $(SDK)/sdk/platform/driver/spi
INC += -I $(SDK)/sdk/platform/driver/spi_flash
INC += -I $(SDK)/sdk/platform/driver/hw_otpc
INC += -I $(SDK)/sdk/platform/driver/timer
INC += -I $(SDK)/sdk/platform/driver/dma
INC += -I $(SDK)/sdk/platform/driver/reg
INC += -I $(SDK)/sdk/platform/system_library/include
INC += -I $(SDK)/sdk/common_project_files
INC += -I $(SDK)/sdk/platform/utilities/otp_hdr
# ---- 完整 include 路径列表 ----
# 从 SDK 示例抽取的头文件目录，以 SDK 根目录为基准。
INC := $(CENTRAL_INC) -I config -I src
INC += $(addprefix -I$(SDK)/,$(shell cat $(INC_PATHS)))
INC += $(if $(CENTRAL_INC),-I $(SDK)/third_party/rand)


# ---------- 编译选项 ----------
DEFS  = -D__DA14585__
ifeq ($(MODE),central)
DEFS += $(CENTRAL_DEFS)
else
DEFS += -D__NON_BLE_EXAMPLE__
endif
ifeq ($(MODE),benchmark)
DEFS += -DESL_REFRESH_BENCHMARK=1
endif

# ⚠️ 这三个配置头必须强制包含，且顺序固定（与 Keil 工程 MiscControls 一致）。
#    少了它们 CFG_SPI_DMA_SUPPORT / CFG_PRF / CFG_LP_CLK 等宏都不会生效，
#    表现为「DMA 枚举不存在」或「BLE_NB_PROFILES undeclared」。
DEFS += -include da1458x_config_basic.h
DEFS += -include da1458x_config_advanced.h
DEFS += -include user_config.h

ARCH  = -mcpu=cortex-m0 -mthumb -mfloat-abi=soft
CFLAGS = $(ARCH) $(DEFS) $(INC) \
         -Os -g \
         -ffunction-sections -fdata-sections \
         -fno-common -std=gnu99 \
         -Wall -Wno-unused-variable -Wno-unused-but-set-variable
# ⚠️ 汇编不能用 DEFS 里的 -include（配置头是 C 头，汇编器解析会报
#    "bad instruction" / "junk at end of line"）。只保留 -D 与 -I。
# 注意 filter-out 要连参数一起滤掉（-include xxx.h 是两个词）
ASFLAGS = $(ARCH) -D__DA14585__ $(filter-out -include% da1458x_config_basic.h da1458x_config_advanced.h user_config.h,$(DEFS)) $(INC) -g -x assembler-with-cpp

# 链接：ROM 符号表让链接器知道 ble_init 等在 0x07f02xxx 的地址
LDSCRIPT = $(BUILD)/ldscript.lds
LDFLAGS  = $(ARCH) \
           -T $(LDSCRIPT) \
           -Wl,-L$(SDK)/sdk/common_project_files/misc \
           -Wl,--gc-sections \
           -Wl,-Map=$(BUILD)/$(TARGET).map \
           -Wl,--print-memory-usage \
           -nostartfiles -Wl,-eReset_Handler \
           -specs=nano.specs -specs=nosys.specs -u _printf_float

# ---------- 规则 ----------
.PHONY: all clean size flash flash-info verify-image
all: $(BUILD)/$(TARGET).hex $(BUILD)/$(TARGET).bin

# 链接脚本要过一遍预处理器（.lds.S 里有 #define / #ifdef）
$(LDSCRIPT): $(SDK)/sdk/common_project_files/ldscripts/ldscript_DA14585_586.lds.S \
             $(SDK)/sdk/common_project_files/ldscripts/mem_DA14585_586.lds \
             $(SDK)/sdk/common_project_files/misc/da14585_symbols.lds \
             $(wildcard config/*.h) Makefile $(CENTRAL_DEPS)
	@mkdir -p $(BUILD)
	# ⚠️ 这里不能用 $(DEFS)（含 -include 三个 C 配置头），
	#    否则 stdint.h 等会被插到脚本开头，生成 11000+ 行垃圾，ld 报语法错。
	#    只用 -D 宏 + 必要的 -I。
	$(CC) $(ARCH) -D__DA14585__ $(CENTRAL_DEFS) \
	    -E -P -I config \
	    -I $(SDK)/sdk/platform/include \
	    -I $(SDK)/sdk/platform/include/CMSIS/5.9.0/CMSIS/Core/Include \
	    -I $(SDK)/sdk/common_project_files \
	    -I $(SDK)/sdk/common_project_files/ldscripts \
	    -I $(SDK)/sdk/common_project_files/misc \
	    $< -o $@
ifeq ($(MODE),central)
	# SDK GCC Reset_Handler 以字为单位读取 copy table，而 SDK 脚本写的是字节数。
	sed -i 's/LONG (__data_end__ - __data_start__)/LONG ((__data_end__ - __data_start__) \/ 4)/' $@
endif
	@echo "  已生成链接脚本 $@"

$(BUILD)/%.o: %.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(C_DEPS) -c $< -o $@

# uart_utils.c 单独编译：SDK 里的 void itoa(int, char[]) 与 newlib 的
# char *itoa(int, char*, int) 签名冲突（Keil 的 ARM 库没有 itoa 所以没这问题）。
# 编译时用 -include itoa_fix.h 把 SDK 的 itoa 改名成 sdk_itoa。
$(BUILD)/uart_utils.o: $(SDK)/sdk/platform/driver/uart/uart_utils.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(C_DEPS) -include src/itoa_fix.h -c $< -o $@

$(BUILD)/startup_DA14585_586.o: startup_DA14585_586.S
	@mkdir -p $(BUILD)
	$(CC) $(ASFLAGS) -c -o $@ $<

$(BUILD)/ivtable_DA14585_586.o: ivtable_DA14585_586.S
	@mkdir -p $(BUILD)
	$(CC) $(ASFLAGS) -c -o $@ $<

$(BUILD)/$(TARGET).elf: $(OBJS) $(LDSCRIPT) $(CENTRAL_LIB)
	$(CC) $(OBJS) $(CENTRAL_LIB) $(LDFLAGS) -o $@
	$(SIZE) $@

$(BUILD)/$(TARGET).hex: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

size: $(BUILD)/$(TARGET).elf
	$(SIZE) -A $<

clean:
	rm -rf $(BUILD)


# ---- 打包成 SPI flash 镜像（可用 UART 烧录，无需调试器）----
# 详细说明见 Makefile.flash
flash: $(BUILD)/$(TARGET).bin
	@$(MAKE) -f Makefile.flash BUILD=$(BUILD) flash
	@$(MAKE) verify-image

verify-image: $(BUILD)/full.img
	python3 verify_image.py $(BUILD)/full.img

flash-info: flash
	@$(MAKE) -f Makefile.flash BUILD=$(BUILD) flash-info

ifeq ($(MODE),central)
$(OBJS): Makefile Makefile.central
-include $(OBJS:.o=.d)
endif

.PHONY: central
central:
	$(MAKE) MODE=central all flash
