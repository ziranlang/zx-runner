# The SDK owns compilation. This module selects the files shipped together.
.PHONY: runner runner-web runner-android runner-windows runner-pack-linux runner-pack-windows runner-pack-web runner-pack-android
RUNNER_LINUX := $(BUILD_DIR)/ziran-run $(addprefix $(BUILD_DIR)/zx-,html.so view.so data.so modules.so http.so) $(ZX_SERVICES)
RUNNER_WINDOWS := $(BUILD_DIR)/ziran-run.exe $(filter %.dll,$(WINDOWS_LIBRARIES))
runner: $(RUNNER_LINUX)
runner-windows: $(RUNNER_WINDOWS)
runner-web: RUNNER_PROFILE ?= zx-runner/web-providers.tsx
runner-android: RUNNER_PROFILE ?= zx-runner/providers.tsx
runner-web:
ifdef RUNNER_STANDALONE
	python3 zx-runner/web_build.py $(BUILD_DIR)/zx-runner
else
	python3 tools/zx-opcodes.py --check
	ZIRAN_WEB_RUNNER=1 ./ziran build $(RUNNER_PROFILE) --target web -o $(BUILD_DIR)/zx-runner
endif
runner-android:
	ZIRAN_ANDROID_RUNNER=1 ZIRAN_ANDROID_APK=$(abspath $(BUILD_DIR)/zx-runner.apk) sh android/build.sh build $(RUNNER_PROFILE)
ifdef RUNNER_STANDALONE
$(RUNNER_LINUX) $(BUILD_DIR)/ziran-run.exe: zx-runner/providers.json zx-runner/hosts.mk
ZX_RUN_FLAGS += -DZX_STANDALONE
WINDOWS_FLAGS += -DZX_STANDALONE
runner-pack-linux: runner
	python3 zx-runner/pack.py linux-x86_64 $(RUNNER_LINUX) tools/desktop.py site/assets/logo-capybara.png
runner-pack-windows: runner-windows
	python3 zx-runner/pack.py windows-x86_64 $(RUNNER_WINDOWS) $(BUILD_DIR)/licenses/av_libglesv2.txt $(BUILD_DIR)/licenses/sqlite3.txt $(BUILD_DIR)/licenses/libcurl-x64.txt site/assets/logo-capybara.png
else
runner-pack-linux runner-pack-windows:
	$(MAKE) -C zx-runner SDK=.. RUNTIME=../zx-runtime restore-desktop
	$(MAKE) -C zx-runner SDK=.. RUNTIME=../zx-runtime $(patsubst runner-%,%,$@)
endif
runner-pack-web: runner-web
	python3 zx-runner/pack.py web $(BUILD_DIR)/zx-runner.html $(BUILD_DIR)/zx-runner.js $(BUILD_DIR)/zx-runner-guest.js $(BUILD_DIR)/zx-runner-native-module.mjs $(BUILD_DIR)/zx-runner.wasm site/assets/logo-capybara.png
runner-pack-android: runner-android
	python3 zx-runner/pack.py android $(BUILD_DIR)/zx-runner.apk

.PHONY: linux-providers
linux-providers: $(filter %.so,$(RUNNER_LINUX))

# Dependency discovery uses the SDK's evaluated source and header sets.
.PHONY: runner-driver-inputs
runner-driver-inputs:
	@python3 zx-runner/provider_inputs.py $(CLI_RUNNER_INPUTS) -- $(CC) -std=gnu11 -Isrc $(ZX_RUN_FLAGS) -pthread $(shell pkg-config --cflags libxml-2.0) -o /dev/null $(ZX_RUN_SRCS) $(ZX_POSIX_HOST)
