CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS ?=
LDFLAGS ?=
LDLIBS ?=
RUBY ?= ruby

BUILD_DIR   := build
NATIVE_DIR  := $(BUILD_DIR)/native
MINGW64_DIR := $(BUILD_DIR)/mingw64
MINGW32_DIR := $(BUILD_DIR)/mingw32

SRCS     := $(wildcard src/*.cpp)
LIB_SRCS := $(filter-out src/HuDiskImage.cpp,$(SRCS))

NATIVE_OBJS     := $(patsubst src/%.cpp,$(NATIVE_DIR)/obj/%.o,$(SRCS))
NATIVE_LIB_OBJS := $(patsubst src/%.cpp,$(NATIVE_DIR)/obj/%.o,$(LIB_SRCS))
NATIVE_TARGET   := $(NATIVE_DIR)/HuDiskImage

TEST_SRCS   := $(wildcard test/cpp/*.cpp)
TEST_OBJS   := $(patsubst test/cpp/%.cpp,$(NATIVE_DIR)/tests/obj/%.o,$(TEST_SRCS))
TEST_TARGET := $(NATIVE_DIR)/tests/hudisk_tests

MINGW64_CXX ?= x86_64-w64-mingw32-g++
MINGW32_CXX ?= i686-w64-mingw32-g++
MINGW_FLAGS := -std=c++20 -O2 -Wall -Wextra -Wpedantic -static -static-libgcc -static-libstdc++
MINGW_LDLIBS := -lshell32

MINGW64_OBJS := $(patsubst src/%.cpp,$(MINGW64_DIR)/obj/%.o,$(SRCS))
MINGW32_OBJS := $(patsubst src/%.cpp,$(MINGW32_DIR)/obj/%.o,$(SRCS))

.PHONY: all native mingw64 mingw32 test clean check-types

all: native

native: $(NATIVE_TARGET)

$(NATIVE_TARGET): $(NATIVE_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(NATIVE_DIR)/obj/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -Isrc -MMD -MP -c $< -o $@

$(TEST_TARGET): $(NATIVE_LIB_OBJS) $(TEST_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(NATIVE_DIR)/tests/obj/%.o: test/cpp/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -Isrc -Itest/cpp -MMD -MP -c $< -o $@

test: $(NATIVE_TARGET) $(TEST_TARGET)
	$(TEST_TARGET)
	HUDISK_BIN=$(abspath $(NATIVE_TARGET)) $(RUBY) test/generated_test.rb
	HUDISK_BIN=$(abspath $(NATIVE_TARGET)) $(RUBY) test/smoke_test.rb

mingw64: $(MINGW64_DIR)/HuDiskImage.exe

$(MINGW64_DIR)/HuDiskImage.exe: $(MINGW64_OBJS)
	@mkdir -p $(dir $@)
	$(MINGW64_CXX) $(MINGW_FLAGS) -o $@ $^ $(MINGW_LDLIBS)

$(MINGW64_DIR)/obj/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(MINGW64_CXX) $(MINGW_FLAGS) -Isrc -MMD -MP -c $< -o $@

mingw32: $(MINGW32_DIR)/HuDiskImage.exe

$(MINGW32_DIR)/HuDiskImage.exe: $(MINGW32_OBJS)
	@mkdir -p $(dir $@)
	$(MINGW32_CXX) $(MINGW_FLAGS) -o $@ $^ $(MINGW_LDLIBS)

$(MINGW32_DIR)/obj/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(MINGW32_CXX) $(MINGW_FLAGS) -Isrc -MMD -MP -c $< -o $@

clean:
	rm -rf $(NATIVE_DIR) $(MINGW64_DIR) $(MINGW32_DIR)

check-types:
	@if grep -RInE '\blong[[:space:]]+long\b|\bint64_t\b|\buint64_t\b' src; then \
		echo "forbidden 64-bit type found"; exit 1; \
	else \
		echo "type check OK"; \
	fi

-include $(NATIVE_OBJS:.o=.d) $(TEST_OBJS:.o=.d) \
         $(MINGW64_OBJS:.o=.d) $(MINGW32_OBJS:.o=.d)
