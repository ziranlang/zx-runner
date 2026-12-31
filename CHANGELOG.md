# Changelog

## [Unreleased]
- Direct Linux images load the audio service when they import it.
- Linux applications can open resizable windows from one running image and share their existing state.
- Linux can load UTF-8 buffer services through `zx_c_service_v1` independently of the runtime memory layout.
- Package host icons directly from the runner repository.
- Windows opens graphical `.zx` files from Explorer without an extra console. Command-line programs keep their console output.
- `ziran run` prepares and loads compiled functions on a separate thread, so animated programs no longer miss frames when they start to run faster.
- On Linux x86-64, programs of 256 KB or more start faster from the second launch on. The runner keeps their machine code in the compiler cache and checks each function before use. `ZIRAN_KEEP_CODE=0` turns this off. Programs of 4 MB or more take memory from the system in larger steps.
- Launch pre-opened POSIX images and `ziran run` programs with application arguments isolated from runner options, including `--help`.
- Load the Linux tray provider for direct ZX applications that import it.
- Compare provider and app names in eight-character blocks on x86-64. Use AVX and batched AVX-512 for floating-point array searches on Linux x86-64. Use vector integer search, reversal, Unicode conversion and root scans from the shared runtime.
- Recognize window.control as a desktop host operation in portable images.
- Linux launchers can retain a checked index of functions that use host services.
- Speed up unsigned arithmetic loops, periodic branch sums and ordered floating-point sums on Linux.
- Search text in groups of eight on ARM NEON and x86 SSE2 hosts. Linux x86-64 also accelerates ASCII conversion and launches images directly without a shell.
- Deliver HTML resize events, media query changes and animation frames in dynamically loaded Linux windows.
- Start direct command-line images faster when only C library host functions are needed.
- On Linux, set `ZIRAN_SHARE_IMAGE=1` to reuse identical sealed app images across launches by the same user.
- Keep the newest web file selection when reads finish out of order and update cached assets without interrupting running programs.
- Preserve custom Linux launcher actions and translations on upgrade and leave unrelated launch commands untouched.
- Run graphical programs on Mac and iOS with the shared ZX renderer and install on a paired iPhone or iPad with `make install-ios`.
- Build and package the Linux, Windows, Android and web runners from shared sources without an SDK checkout.
- List and call library exports on desktop, in the standalone console and in the native iOS app.
- Open ZX programs directly on Linux, Windows, Android and the web with installable, self-contained host packages.
- Build the console runner directly from the shared runtime without the SDK.
- Open console programs from Finder and Files with the native Mac and iOS targets.
- Install the universal Mac app with Finder or the per-user installer.
- Android recognizes `.zx` paths sent as generic binary files, asks before running external programs and preserves the current program on cancellation.
