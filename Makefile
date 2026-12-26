# Only the shared runtime and its locked modules are needed for native console hosts.
REVISION := 11c180929d0e5bcd980c0f626557bffce90b75d7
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
