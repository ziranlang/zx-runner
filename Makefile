# Only the shared runtime and its locked modules are needed for native console hosts.
# providers.json names the runtime that its sources belong to.
REVISION := $(shell python3 -c 'import json; print(json.load(open("providers.json"))["runtime"])')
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

build/host-names: tests/host_names.c src/zx/host_bindings.h $(HEADERS) Makefile
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FLAGS) -I$(RUNTIME)/src/zx $< -o $@

check: build/zx-console build/host-names
	./build/host-names
	python3 tests/console.py $<

.PHONY: apple-spec apple
apple-spec:
	python3 apple/project.py $(or $(wildcard $(PROVIDERS)-apple),$(PROVIDERS))
apple: apple-spec
	xcodegen generate --spec Runner.json

ios install-ios: apple
	bash apple/ios.sh $(if $(filter install-ios,$@),install,build)

HOSTS := linux windows android web
RESTORES := $(addprefix restore-,$(HOSTS)) restore-desktop restore-apple
HOST_TARGETS := apple apple-spec ios install-ios display-test $(HOSTS) $(addprefix pack-,$(HOSTS)) $(RESTORES) restore-hosts
ifneq ($(filter $(HOST_TARGETS),$(MAKECMDGOALS)),)
LOCAL_DESKTOP := $(if $(SDK),$(filter linux pack-linux restore-linux windows pack-windows restore-windows restore-desktop,$(MAKECMDGOALS)))
PROVIDERS := .deps/hosts-$(shell python3 -c 'from profile_data import ROOT, digest; print(digest(ROOT / "providers.json")[:16])' )-$(REVISION)$(if $(SDK),-local)$(if $(LOCAL_DESKTOP),-desktop)
endif
.PHONY: $(HOST_TARGETS)
$(filter-out restore-apple,$(RESTORES)): restore-hosts
restore-hosts restore-apple: $(if $(SDK),,restore)
	python3 providers.py $(RUNTIME) $(PROVIDERS)$(if $(filter restore-apple,$@),-apple --apple) $(if $(SDK),--sdk $(SDK)) $(if $(LOCAL_DESKTOP),--desktop)

# The pinned sources do not hold Ziran's C compiler, so CC builds their tools.
HOST_BUILD = $(MAKE) -C $(PROVIDERS) FRONTEND_MAKEFILES= RUNNER_STANDALONE=1 BUILD_DIR=$(abspath build)$(if $(LOCAL_DESKTOP),, SELF=0)
linux pack-linux:
	$(HOST_BUILD) $(abspath build)/ziran-cache
	$(abspath build)/ziran-cache $(HOST_BUILD) $(if $(filter pack-linux,$@),runner-pack-linux,runner)
windows pack-windows android pack-android web pack-web:
	$(HOST_BUILD) runner-$@

display-test:
	$(HOST_BUILD) runner-display-test
