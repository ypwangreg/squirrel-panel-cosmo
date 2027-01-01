# One program for Linux, macOS, Windows and the BSDs (x86-64 and ARM64), built with Cosmopolitan Libc:
#   make                     -> o/squirrel-panel.com     (COSMO = where cosmocc was unpacked)
#   make native              -> o/native/squirrel-panel  (gcc / clang, for this system only)
#   make test                -> unit tests with address and undefined-behaviour checks
#   make check               -> the finished program against a real rime_deployer and over HTTP
COSMO   ?= $(HOME)/cosmocc
CC_NATIVE ?= cc
YAML     = -DYAML_VERSION_MAJOR=0 -DYAML_VERSION_MINOR=2 -DYAML_VERSION_PATCH=5 '-DYAML_VERSION_STRING="0.2.5"' -Ithird_party/libyaml
WARN     = -Wall -Wextra -Wno-unused-parameter -Wno-unused-value -Wno-format-zero-length
DEFS     = -D_GNU_SOURCE -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES $(YAML)
SRC      = $(wildcard src/*.c)
LIB      = $(wildcard third_party/libyaml/*.c) third_party/miniz/miniz.c
HDR      = $(wildcard src/*.h src/*.inc third_party/*/*.h)
TEST     = $(wildcard tests/*.c) $(filter-out src/main.c,$(SRC))
ASSETS   = $(shell find web data -type f)
obj      = $(patsubst %.c,$(1)/%.o,$(2))

all: o/squirrel-panel.com

o/squirrel-panel.com: o/cosmo/link/panel $(ASSETS) LICENSE o/pe_early
	cp $< $@.tmp
	find web data LICENSE -type f | LC_ALL=C sort | zip -q -X -9 $@.tmp -@
	o/pe_early $@.tmp
	mv -f $@.tmp $@
o/pe_early: tools/pe_early.c
	$(CC_NATIVE) -O2 -Wall -Wextra -o $@ $<
o/cosmo/link/panel: $(call obj,o/cosmo,$(SRC) $(LIB))
	@mkdir -p $(@D)
	$(COSMO)/bin/cosmocc -o $@ $^
o/cosmo/%.o: %.c $(HDR)
	@mkdir -p $(@D) $(@D)/.aarch64
	$(COSMO)/bin/cosmocc -O2 $(if $(findstring third_party,$<),-w,$(WARN)) $(DEFS) -c $< -o $@

native: o/native/squirrel-panel
o/native/squirrel-panel: $(call obj,o/native,$(SRC) $(LIB))
	$(CC_NATIVE) -o $@ $^ -lm -lpthread
	@rm -rf o/native/web o/native/data; cp -r web data o/native/
o/native/%.o: %.c $(HDR)
	@mkdir -p $(@D)
	$(CC_NATIVE) -O2 $(if $(findstring third_party,$<),-w,$(WARN)) $(DEFS) -c $< -o $@

test: o/asan/test
	o/asan/test
o/asan/test: $(call obj,o/asan,$(TEST) $(LIB))
	$(CC_NATIVE) -fsanitize=address,undefined -o $@ $^ -lm -lpthread
o/asan/%.o: %.c $(HDR) tests/test.h tests/util.h
	@mkdir -p $(@D)
	$(CC_NATIVE) -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(if $(findstring third_party,$<),-w,$(WARN)) $(DEFS) -c $< -o $@

check: o/squirrel-panel.com
	sh tests/check.sh o/squirrel-panel.com

check-ui: o/squirrel-panel.com
	node tests/ui_check.mjs o/squirrel-panel.com

clean:
	rm -rf o
.PHONY: all native test check check-ui clean
