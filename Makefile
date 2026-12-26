# Only the shared runtime and its locked modules are needed for native console hosts.
REVISION := 92da37f99d72c37137d7d1e943fa34c81fb79122
RUNTIME ?= .deps/zx-runtime-$(REVISION)
CC ?= cc
CFLAGS ?= -O2
FLAGS = -std=c11 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -DZX_PORTABLE -I$(RUNTIME)/src -I$(RUNTIME)/.deps/spec/src
.PHONY: all restore check
all: build/zx-console

restore:
	python3 restore.py $(REVISION) $(RUNTIME)
	$(MAKE) -C $(RUNTIME) restore

-include $(RUNTIME)/portable.mk
ENGINE = $(addprefix $(RUNTIME)/,$(ZX_PORTABLE) src/zx/context.c modules/json/host.c)
HEADERS = $(RUNTIME)/src/platform/launch_args.h $(RUNTIME)/src/platform/launch_json.h $(RUNTIME)/modules/json/host.h $(RUNTIME)/src/platform/posix/image.h $(wildcard $(RUNTIME)/src/zx/*.h $(RUNTIME)/src/zx/*.def $(RUNTIME)/.deps/spec/src/*.h) native/console.h
$(RUNTIME)/src/zx/context.c:
	@echo 'Run make restore first' >&2; exit 1

build/zx-console: native/main.c native/console.c $(ENGINE) $(HEADERS) Makefile
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FLAGS) $(filter %.c,$^) $(LDFLAGS) -lm -o $@

check: build/zx-console
	python3 tests/console.py $<

.PHONY: apple-spec apple
apple-spec: $(ENGINE)
	python3 apple/project.py $(RUNTIME) $(ENGINE)
apple: apple-spec
	xcodegen generate --spec Runner.json

include desktop.mk
ifneq ($(filter linux restore-linux build/ziran-run,$(MAKECMDGOALS)),)
PROVIDERS := .deps/linux-$(shell sha256sum providers.json | cut -c1-16)-$(REVISION)$(if $(SDK),-local)
endif
HOST = $(PROVIDERS)/modules/host
LINUX_SOURCES = $(ZX_DRIVER) $(ZX_PROVIDER_LOADER) $(ZX_DESKTOP) $(ZX_POSIX_HOST) $(ENGINE) $(addprefix $(HOST)/,$(ZX_HOST_SERVICES))
LINUX_HEADERS = $(HEADERS) $(wildcard src/zx/*.h src/platform/*.h src/platform/posix/*.h $(HOST)/*.h)
LINUX_FLAGS = -std=gnu11 -DZIRAN_POSIX_RUNNER -pthread -Isrc -Isrc/zx -I$(HOST) -I$(RUNTIME)/src -I$(RUNTIME)/src/zx -I$(RUNTIME)/src/platform -I$(RUNTIME)/src/platform/posix -I$(RUNTIME)/.deps/spec/src
.PHONY: linux restore-linux
restore-linux: $(if $(SDK),,restore)
	python3 providers.py $(RUNTIME) $(PROVIDERS) $(if $(SDK),--sdk $(SDK))

linux: build/ziran-run
	$(MAKE) -C $(PROVIDERS) FRONTEND_MAKEFILES= BUILD_DIR=$(abspath build) linux-providers

build/ziran-run: $(LINUX_SOURCES) $(LINUX_HEADERS) Makefile desktop.mk providers.json
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LINUX_FLAGS) $(LINUX_SOURCES) $(LDFLAGS) -Wl,--export-dynamic -ldl -lm -o $@
