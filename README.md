# ZX Runner

Open a portable `.zx` program without installing Ziran or downloading a compiler.
[Download this repository](https://github.com/ziranlang/zx-runner/archive/refs/heads/master.zip), extract it, and use the host for your system. The `hosts` directory contains the complete development builds. No submodule checkout or network access is needed to install them.

Opening a library with the desktop command prints its exports. Use `--call name '[1]' image.zx` to invoke an export. Run programs you trust. A ZX program can use the files, network and other services available to its host. A program that requires additional native providers needs an app package with those providers.

## Linux x86-64

Use Python 3.11 or newer with Pillow, Zenity, shared-mime-info, desktop-file-utils and xdg-utils. The glibc 2.38+ build uses the desktop's system libraries, including SQLite, libxml2, GTK's image libraries, Cairo, Pango, AVIF, EGL and X11 or XWayland.

```sh
python3 install.py
~/.local/bin/zx 'My program.zx'
```

POSIX launchers can pass an open image descriptor above 2 in `ZIRAN_RUN_IMAGE_FD`. Set `argv[0]` to the application path and pass application arguments unchanged, including leading switches. The runner consumes the descriptor, clears the variable and discovers standard providers from the image. This mode cannot be combined with a launch configuration.

Double-click a `.zx` file or open **ZX Runner** in the applications menu to choose a file. `zx-runner` also accepts `--exports image.zx` and `--call name '[1]' image.zx`. With Ziran installed, `zx build` and other SDK commands continue through `ziran`. Each upgrade installs a separate host directory so existing processes retain their matching providers.

## Windows x64

Run `py -3.11 install.py` with Python 3.11 or newer, or use `python install.py` with that interpreter on PATH. The installer registers `.zx` for your account. If Windows already has a preferred app, use **Open with** and select the printed executable. For portable use, extract `hosts/windows-x86_64.zip` and drag a program onto `ziran-run.exe`. Keep its DLLs and license notices together. The association uses `ziran-runw.exe`, the same runner without a console of its own: a program with a window opens only its window, one without a window gets a console. Use `ziran-run.exe` in a terminal.

## macOS on Apple silicon and Intel

Extract [macos.zip](hosts/macos.zip) and drag **ZX Runner.app** into Applications, or run `python3 install.py` with Python 3.11+. The app opens graphical and console `.zx` programs and callable libraries on macOS 13+. This development build is ad hoc signed and has not been notarized. For a local signed build, follow the Xcode instructions below.

## Android

Install [zx-runner.apk](hosts/zx-runner.apk) on ARMv7 or ARM64 and tap **Open .zx**. File managers can open a program directly using either ZX MIME type or a binary content URI whose path ends in `.zx`. If the provider hides the filename or an older Android version misses a name containing multiple dots, use **Open .zx**. The picker also reads non-seekable streams. The APK is a development build. Android supports console and Canvas programs with the included provider profile.

## iPhone and iPad

For native installation, follow [the Apple setup](#native-macos-and-ios-apps) through `make restore-apple` on a Mac with Xcode 15+ and a configured Apple development account. Pair the device in Xcode, enable Developer Mode and use its UDID from Devices and Simulators. Use a bundle ID registered to your team.

```sh
make install-ios IOS_TEAM=YOUR_TEAM_ID IOS_DEVICE=YOUR_DEVICE_UDID IOS_BUNDLE_ID=YOUR_APP_ID
```

This allows Xcode to update provisioning, signs the app, installs it on the selected device and checks the installed app list. Open a trusted `.zx` file from Files. `make ios` checks an unsigned device build without installing anything.

## Web and other devices

Extract `hosts/web.zip` onto an HTTPS static server, or use `python3 install.py --web ./www` to unpack a versioned directory. Open `zx-runner.html`. For local use, run `python3 -m http.server --bind 127.0.0.1` in the extracted folder and open `http://127.0.0.1:8000/zx-runner.html`.

Choose or drop a file. Browsers that support installed web apps can install the runner and cache its host files offline. File associations depend on the browser. The worker never caches user programs. Serve each update from its own directory.

## Source and maintenance

This repository owns the native driver, provider loader, POSIX host, host selection, installation, web document picker, Android activity and capabilities. The host packs are generated outputs. The [ZX runtime](https://git.waozi.xyz/ziran/zx-runtime), [specification](https://git.waozi.xyz/ziran/zx-spec), SDK renderer, provider modules and desktop icon publisher remain shared. The SDK pins this repository at `zx-runner`. All host builds can use the pinned dependencies directly. The [Ziran SDK](https://git.waozi.xyz/ziran/ziran) also exposes these packaging commands.

```sh
tools/native-env make runner-pack-linux
tools/native-env make runner-pack-windows
tools/native-env make runner-pack-web
tools/native-env make runner-pack-android
```

For the Linux integration test, run `python3 test_linux.py hello.zx counter.zx` on a private X display with a disposable HOME and ZX_TEST_HOME set to the same directory, isolated XDG paths, and python-xlib. The inputs are the SDK's `examples/hello-world/main.ts` and `examples/counter/main.tsx` compiled to ZX.

### Independent desktop, Android and web builds

On Linux x86-64, use Make, GCC, curl, Python 3.12+ and the development packages in the [Linux build job](.github/workflows/hosts.yml). From this repository run

```sh
make restore-hosts
make linux
build/ziran-run tests/counter.zx
```

The first step downloads pinned public sources and verifies their hashes. The second compiles the driver, VM, X11 renderer and device providers from source using the shared build rules. It needs neither a local SDK checkout nor the packaged host. For Windows x64 on the same Linux build machine, install the MinGW-w64 x86-64 GCC and binutils packages and unzip. Run `make windows` after the same restore. This produces `build/ziran-run.exe` with the pinned DLLs and licenses. Use `make pack-linux` or `make pack-windows` with Pillow installed to regenerate the corresponding archive in `hosts/`.

For Android, use a Linux x86-64 machine with JDK 17, Android SDK platform 35 or newer, Android build tools, NDK 28.2, libpng development files, pkg-config, zip and unzip. Set `ANDROID_SDK_ROOT` and `ANDROID_NDK_HOME`, then run

```sh
make restore-android
make android
```

The default APK in `build/zx-runner.apk` contains ARMv7 and ARM64 hosts. `make pack-android` updates `hosts/zx-runner.apk`. The build uses the SDK's shared Android packager and compiler-generated service selection in `providers.json`. A changed `providers.tsx` requires a new selection. The APK contains no guest program. Development builds use the local Android debug key.

For the web runner, use Node 22.18+, Emscripten 6.0.6 and Pillow. Set `EMCC` to the Emscripten compiler if it is outside `PATH`. Run

```sh
npm install --no-save --no-package-lock esbuild@0.28.2
make restore-web
make pack-web
node tests/web.mjs
```

The SDK compiler records the build-time capability image `web-profile.zx` and its service and native inputs. The shared web publisher consumes this image when compiling the host. User programs stay outside the archive.

To refresh `providers.json` from a populated SDK with the Linux, Windows cross-compilation, Android and web tools installed, run `python3 zx-runner/provider_inputs.py` at its root. This records recipe inputs and transitive includes against committed revisions. For local Linux development, run `make SDK=.. RUNTIME=../zx-runtime restore-linux` followed by `make SDK=.. RUNTIME=../zx-runtime linux`. This links the current SDK headers and build tools in place. For other targets, pass the same variables to both Make invocations. For the private display test above, pass `--built` before the two image paths to test the freshly linked executable.

### Independent console build

On Linux or macOS with Make, a C11 compiler, curl and Python 3.12+, run

```sh
make restore
make check
build/zx-console tests/hello.zx
build/zx-console --exports tests/library.zx
build/zx-console --call add '[19,23]' tests/library.zx
```

This downloads the pinned public ZX runtime and its locked dependencies once. Further builds work offline. Set `RUNTIME=/path/to/zx-runtime` on the make command line to reuse an existing restored runtime. The console host runs standalone programs without a compiler, SDK or desktop dependencies. Opening a library lists its exports without running it. Pass a JSON array to call an export. Use the full hosts above for graphical programs and device providers. `tests/hello.zx` is the SDK's compiled `examples/hello-world/main.ts`.

### Native macOS and iOS apps

On a Mac with Xcode, install XcodeGen and Pillow. Use Python 3.12+ for the dependency restore. The Apple restore requests the portable runtime, UI sources, their headers and the shared logo. It skips the compiler and the other platforms’ host packages.

```sh
brew install xcodegen
python3 -m pip install Pillow
make restore-apple
make apple
open Runner.xcodeproj
```

Choose `Runner-macOS` for macOS 13+ or `Runner-iOS` for iOS 16+. Select your signing team before installing to an iPhone or iPad. The two targets share the document picker, `.zx` document type and C console host. Use **Open .zx** or open a trusted program from Finder or Files. The app shows the last 256 KiB of output when the program finishes. Opening a library lets you choose an export and call it with a JSON array. The Xcode targets use the shared ZX scene renderer for graphical programs, with Core Text, Image I/O and native mouse or touch input. Only one graphical document can be active at a time. Custom fonts, IME composition, 3D scenes and platform-specific services are outside this Apple profile.
