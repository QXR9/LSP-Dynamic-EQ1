# Standalone tests against the DSP source compiled into the LSP plugin module.
# Test/build output stays under this workspace's build/ directory.
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
LSP_ROOT := $(abspath $(PROJECT_ROOT)/..)
BUILD_DIR := $(PROJECT_ROOT)/build
LSP_BUILD_DIR := $(BUILD_DIR)/lsp-build
SRC_DIR := $(PROJECT_ROOT)/src/dynamic_eq
PLUGIN_MODULE := $(LSP_ROOT)/modules/lsp-plugins-dyna-processor
PLUGIN_DSP := $(PLUGIN_MODULE)/src/main/plug/dynamic_eq_dsp.cpp
LSP_CONFIG_SOURCE := $(LSP_ROOT)/.config.mk
LSP_CONFIG := $(BUILD_DIR)/lsp-config.mk

CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic -pthread
LSP_INCLUDES := \
	-I"$(LSP_ROOT)/modules/lsp-common-lib/include" \
	-I"$(LSP_ROOT)/modules/lsp-dsp-lib/include" \
	-I"$(LSP_ROOT)/modules/lsp-dsp-units/include" \
	-I"$(PLUGIN_MODULE)/include" \
	-I"$(LSP_ROOT)/modules/lsp-lltl-lib/include" \
	-I"$(LSP_ROOT)/modules/lsp-runtime-lib/include"

LSP_OBJECTS := \
	$(LSP_BUILD_DIR)/target/lsp-common-lib/lsp-common-lib.o \
	$(LSP_BUILD_DIR)/target/lsp-dsp-lib/lsp-dsp-lib.o \
	$(LSP_BUILD_DIR)/target/lsp-lltl-lib/lsp-lltl-lib.o \
	$(LSP_BUILD_DIR)/target/lsp-runtime-lib/lsp-runtime-lib.o \
	$(LSP_BUILD_DIR)/target/lsp-dsp-units/lsp-dsp-units.o

.PHONY: all build test lsp-deps

all: test

$(BUILD_DIR):
	mkdir -p "$@"

$(LSP_CONFIG): $(LSP_CONFIG_SOURCE) | $(BUILD_DIR)
	sed 's#$(LSP_ROOT)/\.build#$(LSP_BUILD_DIR)#g' "$<" > "$@"

# This target compiles only DSP-units and its declared LSP library dependencies.
# It does not fetch sources, install files, or build plugins.
lsp-deps: $(LSP_CONFIG)
	$(MAKE) -C "$(LSP_ROOT)/modules/lsp-dsp-units/src" \
		all CONFIG="$(LSP_CONFIG)"

$(BUILD_DIR)/test_dynamic_eq: $(PLUGIN_DSP) \
                              $(PLUGIN_MODULE)/include/private/plugins/dynamic_eq_dsp.h \
                              $(PLUGIN_MODULE)/include/private/plugins/dynamic_eq_params.h \
                              $(SRC_DIR)/include/dynamic_eq/dynamic_eq_processor.cpp \
                              $(SRC_DIR)/include/dynamic_eq/dynamic_eq_processor.h \
                              $(SRC_DIR)/include/dynamic_eq/dynamic_eq.h \
                              $(SRC_DIR)/test_dynamic_eq.cpp lsp-deps | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(LSP_INCLUDES) -I"$(SRC_DIR)" \
		$(PLUGIN_DSP) \
		$(SRC_DIR)/include/dynamic_eq/dynamic_eq_processor.cpp \
		$(SRC_DIR)/test_dynamic_eq.cpp $(LSP_OBJECTS) \
		-ldl -lrt -lsndfile -o "$@"

$(BUILD_DIR)/test_stereo_stability: $(PLUGIN_DSP) \
                                    $(PLUGIN_MODULE)/include/private/plugins/dynamic_eq_dsp.h \
                                    $(PLUGIN_MODULE)/include/private/plugins/dynamic_eq_params.h \
                                    $(SRC_DIR)/include/dynamic_eq/dynamic_eq_processor.cpp \
                                    $(SRC_DIR)/include/dynamic_eq/dynamic_eq_processor.h \
                                    $(SRC_DIR)/test_stereo_stability.cpp lsp-deps | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(LSP_INCLUDES) -I"$(SRC_DIR)" \
		$(PLUGIN_DSP) \
		$(SRC_DIR)/include/dynamic_eq/dynamic_eq_processor.cpp \
		$(SRC_DIR)/test_stereo_stability.cpp $(LSP_OBJECTS) \
		-ldl -lrt -lsndfile -o "$@"

build: $(BUILD_DIR)/test_dynamic_eq $(BUILD_DIR)/test_stereo_stability

test: build
	"$(BUILD_DIR)/test_dynamic_eq"
	"$(BUILD_DIR)/test_stereo_stability"
