UNAME_S := $(shell uname -s)

ifneq ($(wildcard ../aegis-core/mk/portable_openssl3.mk),)
  include ../aegis-core/mk/portable_openssl3.mk
  PORTABLE_REL_CFLAGS  := -include $(AEGIS_GLIBC_COMPAT_HPP)
  PORTABLE_REL_LDFLAGS := -static-libstdc++ -static-libgcc -Wl,--as-needed
else
  PORTABLE_REL_CFLAGS  :=
  ifeq ($(UNAME_S),Linux)
    PORTABLE_REL_LDFLAGS := -static-libstdc++ -static-libgcc -Wl,--as-needed
  else
    PORTABLE_REL_LDFLAGS :=
  endif
  define AEGIS_VERIFY_PORTABLE_LINUX_ABI
	@true
  endef
endif

CXX ?= g++
ifeq ($(UNAME_S),Darwin)
  GC_SECTIONS_LDFLAGS := -Wl,-dead_strip
  STRIP_CMD := strip -x
  THREAD_LDFLAGS := -lpthread
  DARWIN_MIN_FLAGS := -mmacosx-version-min=14.0
  ASAN_TEST_OPTIONS := halt_on_error=1
else
  GC_SECTIONS_LDFLAGS := -Wl,--gc-sections
  STRIP_CMD := strip -s
  THREAD_LDFLAGS := -lpthread -lm
  DARWIN_MIN_FLAGS :=
  ASAN_TEST_OPTIONS := detect_leaks=1:halt_on_error=1
endif

BINARY := bin/specula-flame
ORACLE_ASAN := build/specula-flame-arch30-oracle-asan
ORACLE_O3 := build/specula-flame-arch30-oracle-o3
OBJDIR := obj
REL_CXXFLAGS := -O3 -ffunction-sections -fdata-sections -std=c++20 -Wall -Wextra -Werror $(DARWIN_MIN_FLAGS) $(PORTABLE_REL_CFLAGS)
ASAN_CXXFLAGS := -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -std=c++20 -Wall -Wextra -Werror

.PHONY: all build lint test prove clean

all: build test

$(OBJDIR)/specula_flame_cli.o: src/native/specula_flame_cli.cpp include/specula_flame_engine.hpp include/specula_flame_gate_kernel.hpp
	@mkdir -p $(OBJDIR)
	$(CXX) $(REL_CXXFLAGS) -c $< -o $@

$(BINARY): $(OBJDIR)/specula_flame_cli.o
	@mkdir -p bin
	$(CXX) $(REL_CXXFLAGS) $< -o $@ $(PORTABLE_REL_LDFLAGS) $(GC_SECTIONS_LDFLAGS) $(THREAD_LDFLAGS)
	$(STRIP_CMD) $@
	chmod 755 $@
	$(call AEGIS_VERIFY_PORTABLE_LINUX_ABI,$@)

build: $(BINARY)

lint:
	$(CXX) -fsyntax-only -std=c++20 -Wall -Wextra -Werror src/native/specula_flame_cli.cpp
	$(CXX) -fsyntax-only -std=c++20 -Wall -Wextra -Werror test/specula_flame_arch30_oracle.cpp

$(ORACLE_ASAN): test/specula_flame_arch30_oracle.cpp include/specula_flame_engine.hpp include/specula_flame_gate_kernel.hpp | $(BINARY)
	@mkdir -p build
	$(CXX) $(ASAN_CXXFLAGS) $< -o $@ $(THREAD_LDFLAGS)

$(ORACLE_O3): test/specula_flame_arch30_oracle.cpp include/specula_flame_engine.hpp include/specula_flame_gate_kernel.hpp | $(BINARY)
	@mkdir -p build
	$(CXX) -O3 -std=c++20 -Wall -Wextra -Werror $< -o $@ $(THREAD_LDFLAGS)

test: $(BINARY) $(ORACLE_ASAN) $(ORACLE_O3)
	ASAN_OPTIONS=$(ASAN_TEST_OPTIONS) UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(ORACLE_ASAN) ./$(BINARY)
	./$(ORACLE_O3) ./$(BINARY)

prove:
	../aegis-core/bin/aegisc prove src/aegis/specula_flame_gate_kernel.aeg --no-cache
	../aegis-core/bin/aegisc test src/aegis/specula_flame_gate_kernel.aeg

clean:
	rm -rf $(OBJDIR) build/ bin/
