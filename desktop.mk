# Relative paths allow the SDK to use the same sources through its mounts.
ZX_DESKTOP := src/zx/apps.c src/zx/verified.c
ZX_DRIVER := src/zx/main.c
ZX_PROVIDER_LOADER := src/zx/runner.c src/zx/hot_code.c src/zx/ui/timers.c
ZX_HOST_SERVICES := services.c c_service.c
ZX_POSIX_HOST := src/platform/posix/host.c
