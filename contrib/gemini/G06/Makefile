# SPDX-License-Identifier: Apache-2.0
# OpenPeripheralCore G06 Independent Specification Oracle (STM32 HAL / CMSIS-Driver)

REPO_ROOT := ../../..
BUILD_DIR := $(REPO_ROOT)/build/g06-oracle

CC      ?= cc
CFLAGS  := -std=c11 -Wall -Wextra -Werror -pedantic

INC_CORE  := -I$(REPO_ROOT)/include -I.
INC_STM32 := -I$(REPO_ROOT)/compat/stm32-hal/include
INC_CMSIS := -I$(REPO_ROOT)/compat/cmsis-driver/include
INC_MOCK  := -I$(REPO_ROOT)/tests/compat

SRC_TIME  := $(REPO_ROOT)/src/core/time.c
SRC_STM32 := $(REPO_ROOT)/compat/stm32-hal/src/stm32_hal_compat.c
SRC_CMSIS := $(REPO_ROOT)/compat/cmsis-driver/src/mcu_hal_cmsis_driver.c
SRC_MOCK  := $(REPO_ROOT)/tests/compat/mock_native.c

BIN_STM32   := $(BUILD_DIR)/test_stm32_oracle
BIN_CMSIS   := $(BUILD_DIR)/test_cmsis_oracle
BIN_DIFF    := $(BUILD_DIR)/test_mock_vs_impl
BIN_FAILVEC := $(BUILD_DIR)/test_minimal_failing_vectors

.PHONY: all build run run-passing run-failing-vectors clean

all: build

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BIN_STM32): test_stm32_oracle.c oracle_native.c oracle_native.h $(SRC_TIME) $(SRC_STM32) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INC_CORE) $(INC_STM32) \
		$(SRC_TIME) oracle_native.c $(SRC_STM32) test_stm32_oracle.c -o $@

$(BIN_CMSIS): test_cmsis_oracle.c oracle_native.c oracle_native.h $(SRC_TIME) $(SRC_CMSIS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INC_CORE) $(INC_CMSIS) \
		$(SRC_TIME) oracle_native.c $(SRC_CMSIS) test_cmsis_oracle.c -o $@

$(BIN_DIFF): test_mock_vs_impl.c $(SRC_TIME) $(SRC_MOCK) $(SRC_STM32) $(SRC_CMSIS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INC_CORE) $(INC_STM32) $(INC_CMSIS) $(INC_MOCK) \
		$(SRC_TIME) $(SRC_MOCK) $(SRC_STM32) $(SRC_CMSIS) test_mock_vs_impl.c -o $@

$(BIN_FAILVEC): test_minimal_failing_vectors.c oracle_native.c oracle_native.h $(SRC_TIME) $(SRC_STM32) $(SRC_CMSIS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INC_CORE) $(INC_STM32) $(INC_CMSIS) \
		$(SRC_TIME) oracle_native.c $(SRC_STM32) $(SRC_CMSIS) test_minimal_failing_vectors.c -o $@

build: $(BIN_STM32) $(BIN_CMSIS) $(BIN_DIFF) $(BIN_FAILVEC)

run-passing: $(BIN_STM32) $(BIN_CMSIS) $(BIN_DIFF)
	$(BIN_STM32)
	$(BIN_CMSIS)
	$(BIN_DIFF)

run-failing-vectors: $(BIN_FAILVEC)
	$(BIN_FAILVEC)

run: run-passing run-failing-vectors

clean:
	rm -rf $(BUILD_DIR)
