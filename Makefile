# Only the shared runtime and its locked modules are needed for native console hosts.
REVISION := 7100f79dcc3b59d5672826b83bc2cd769d3951b1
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

ifneq ($(filter linux windows pack-linux pack-windows restore-linux restore-windows restore-desktop,$(MAKECMDGOALS)),)
PROVIDERS := .deps/desktop-$(shell sha256sum providers.json | cut -c1-16)-$(REVISION)$(if $(SDK),-local)
endif
.PHONY: linux windows pack-linux pack-windows restore-linux restore-windows restore-desktop
restore-linux restore-windows: restore-desktop
restore-desktop: $(if $(SDK),,restore)
	python3 providers.py $(RUNTIME) $(PROVIDERS) $(if $(SDK),--sdk $(SDK))

DESKTOP_BUILD = $(MAKE) -C $(PROVIDERS) FRONTEND_MAKEFILES= RUNNER_STANDALONE=1 BUILD_DIR=$(abspath build)
linux pack-linux:
	$(DESKTOP_BUILD) $(abspath build)/ziran-cache
	$(abspath build)/ziran-cache $(DESKTOP_BUILD) $(if $(filter pack-linux,$@),runner-pack-linux,runner)
windows pack-windows:
	$(DESKTOP_BUILD) runner-$(if $(filter pack-windows,$@),pack-)windows
