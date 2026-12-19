CXX_HOST ?= g++
CXX_WIN64 ?= x86_64-w64-mingw32ucrt-g++
CXX_WIN32 ?= i686-w64-mingw32-g++
RUBY ?= ruby
ZIP ?= zip
TAR ?= tar
SHA256SUM ?= sha256sum
VERSION ?= $(shell sed -n 's/^#define HUDISK_VERSION "\([^"]*\)"/\1/p' src/version.hpp)

CPPFLAGS ?=
LDFLAGS_HOST ?=
LDLIBS_HOST ?=
LDFLAGS_WIN ?=
LDLIBS_WIN ?= -lshell32

CXXFLAGS_COMMON ?= -std=c++20 -O2 -Wall -Wextra -Wpedantic
CXXFLAGS_HOST ?= $(CXXFLAGS_COMMON)
CXXFLAGS_WIN ?= $(CXXFLAGS_COMMON) -static -static-libgcc -static-libstdc++

BUILD_DIR := build
HOST_DIR := $(BUILD_DIR)/host
WIN64_DIR := $(BUILD_DIR)/win64
WIN32_DIR := $(BUILD_DIR)/win32

SOURCE_FILES := $(wildcard src/*.cpp)
LIBRARY_FILES := $(filter-out src/HuDiskImage.cpp,$(SOURCE_FILES))
TEST_FILES := $(wildcard test/cpp/*.cpp)

HOST_OBJECTS := $(patsubst src/%.cpp,$(HOST_DIR)/obj/%.o,$(SOURCE_FILES))
HOST_LIBRARY_OBJECTS := $(patsubst src/%.cpp,$(HOST_DIR)/obj/%.o,$(LIBRARY_FILES))
HOST_TEST_OBJECTS := $(patsubst test/cpp/%.cpp,$(HOST_DIR)/test/obj/%.o,$(TEST_FILES))
WIN64_OBJECTS := $(patsubst src/%.cpp,$(WIN64_DIR)/obj/%.o,$(SOURCE_FILES))
WIN32_OBJECTS := $(patsubst src/%.cpp,$(WIN32_DIR)/obj/%.o,$(SOURCE_FILES))

HOST_PROGRAM := $(HOST_DIR)/HuDiskImage
HOST_TEST_PROGRAM := $(HOST_DIR)/test/hudisk_tests
WIN64_PROGRAM := $(WIN64_DIR)/HuDiskImage.exe
WIN32_PROGRAM := $(WIN32_DIR)/HuDiskImage.exe
RELEASES_DIR := $(BUILD_DIR)/releases
RELEASE_DIR := $(RELEASES_DIR)/HuDiskImage-$(VERSION)
RELEASE_SOURCE := $(RELEASES_DIR)/HuDiskImage-$(VERSION)-source.tar.gz
RELEASE_ZIP := $(RELEASES_DIR)/HuDiskImage-$(VERSION).zip
RELEASE_TAR := $(RELEASES_DIR)/HuDiskImage-$(VERSION).tar.gz

.PHONY: all host win64 win32 test release clean check-types

all: host

host: $(HOST_PROGRAM)

win64: $(WIN64_PROGRAM)

win32: $(WIN32_PROGRAM)

# 3環境の実行ファイルとソース一式をまとめ、チェックサム付き配布物を作る。
release: $(HOST_PROGRAM) $(WIN64_PROGRAM) $(WIN32_PROGRAM)
	@mkdir -p $(RELEASE_DIR)
	cp $(HOST_PROGRAM) $(RELEASE_DIR)/HuDiskImage-$(VERSION)-linux-x86_64
	cp $(WIN64_PROGRAM) $(RELEASE_DIR)/HuDiskImage-$(VERSION)-windows-x86_64.exe
	cp $(WIN32_PROGRAM) $(RELEASE_DIR)/HuDiskImage-$(VERSION)-windows-i686.exe
	cp README.md LICENSE HuDiskImage_spec.md $(RELEASE_DIR)/
	sed 's/@VERSION@/$(VERSION)/g' release/RELEASE_NOTES.md.in > $(RELEASE_DIR)/RELEASE_NOTES.md
	$(TAR) -czf $(RELEASE_SOURCE) -C . Makefile README.md LICENSE HuDiskImage_spec.md release src ruby test
	cd $(RELEASE_DIR) && $(SHA256SUM) HuDiskImage-$(VERSION)-linux-x86_64 HuDiskImage-$(VERSION)-windows-x86_64.exe HuDiskImage-$(VERSION)-windows-i686.exe > SHA256SUMS.txt
	cd $(RELEASES_DIR) && $(ZIP) -q -r -FS HuDiskImage-$(VERSION).zip HuDiskImage-$(VERSION)
	$(TAR) -czf $(RELEASE_TAR) -C $(RELEASES_DIR) HuDiskImage-$(VERSION)

$(HOST_PROGRAM): $(HOST_OBJECTS)
	@mkdir -p $(dir $@)
	$(CXX_HOST) $(LDFLAGS_HOST) -o $@ $^ $(LDLIBS_HOST)

$(HOST_DIR)/obj/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX_HOST) $(CPPFLAGS) $(CXXFLAGS_HOST) -Isrc -MMD -MP -c $< -o $@

$(HOST_TEST_PROGRAM): $(HOST_LIBRARY_OBJECTS) $(HOST_TEST_OBJECTS)
	@mkdir -p $(dir $@)
	$(CXX_HOST) $(LDFLAGS_HOST) -o $@ $^ $(LDLIBS_HOST)

$(HOST_DIR)/test/obj/%.o: test/cpp/%.cpp
	@mkdir -p $(dir $@)
	$(CXX_HOST) $(CPPFLAGS) $(CXXFLAGS_HOST) -Isrc -Itest/cpp -MMD -MP -c $< -o $@

$(WIN64_PROGRAM): $(WIN64_OBJECTS)
	@mkdir -p $(dir $@)
	$(CXX_WIN64) $(CXXFLAGS_WIN) $(LDFLAGS_WIN) -o $@ $^ $(LDLIBS_WIN)

$(WIN64_DIR)/obj/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX_WIN64) $(CPPFLAGS) $(CXXFLAGS_WIN) -Isrc -MMD -MP -c $< -o $@

$(WIN32_PROGRAM): $(WIN32_OBJECTS)
	@mkdir -p $(dir $@)
	$(CXX_WIN32) $(CXXFLAGS_WIN) $(LDFLAGS_WIN) -o $@ $^ $(LDLIBS_WIN)

$(WIN32_DIR)/obj/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX_WIN32) $(CPPFLAGS) $(CXXFLAGS_WIN) -Isrc -MMD -MP -c $< -o $@

test: $(HOST_PROGRAM) $(HOST_TEST_PROGRAM)
	$(HOST_TEST_PROGRAM)
	HUDISK_BIN=$(abspath $(HOST_PROGRAM)) $(RUBY) test/generated_test.rb
	HUDISK_BIN=$(abspath $(HOST_PROGRAM)) $(RUBY) test/hdd_test.rb
	HUDISK_BIN=$(abspath $(HOST_PROGRAM)) $(RUBY) test/smoke_test.rb

check-types:
	@if grep -RInE '\blong[[:space:]]+long\b|\bint64_t\b|\buint64_t\b' src; then \
		echo "forbidden 64-bit type found"; exit 1; \
	else \
		echo "type check OK"; \
	fi

clean:
	rm -rf $(BUILD_DIR)

-include $(HOST_OBJECTS:.o=.d) $(HOST_TEST_OBJECTS:.o=.d) \
	 $(WIN64_OBJECTS:.o=.d) $(WIN32_OBJECTS:.o=.d)
