#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../platform/launch_args.h"
#include "../platform/launch_json.h"
#include "image.h"
#include <stdlib.h>
#include <string.h>
#if defined(ZIRAN_POSIX_RUNNER) || defined(_WIN32)
#define ZIRAN_CONFIGURABLE_RUNNER
#include "runner.h"
#endif
#ifdef _WIN32
void zx_windows_runner_streams(int window);
#endif
#ifdef ZIRAN_POSIX_RUNNER
#include "run_config.h"
#include "execution_profile.h"
#include "trace_compiler.h"
#include <inttypes.h>
#include "cpu_profile.h"
#include <unistd.h>
#ifdef __linux__
#include "aot_profile.h"

static void write_training(const char *path, const ZxExecutionProfile *profile,
                           const char *image) {
  char abi[65];
  zx_profile_abi(abi);
  FILE *out = fopen(path, "w");
  if (!out) {
    zx_error("cannot create ZX01 training profile: %s", path);
  }
  fprintf(out, ZX_AOT_PROFILE_HEADER "\n%s\n%s\n", image, abi);
  for (uint32_t i = 0; i < profile->count; ++i) {
    fprintf(out, "%u\t%" PRIu64 "\n", i, profile->entries[i].compiled);
  }
  if (ferror(out) || fclose(out)) {
    zx_error("cannot finish ZX01 training profile: %s", path);
  }
}
#endif

/* Record identifiers only. Never serialize arguments, source, or results. */
static void profile_name(FILE *out, ZxRuntime *runtime, uint32_t id) {
  char *name = zx_to_utf8(runtime, runtime->program.strings[id]);
  for (unsigned char *p = (unsigned char *)name; *p; ++p) {
    fputc(*p < 32 || *p == 127 ? '_' : *p, out);
  }
  free(name);
}

static void write_module_profile(const char *path, ZxExecutionProfile *profile) {
  ZxModuleTrace *trace = profile->trace;
  ZxRuntime *r = profile->runtime;
  FILE *out = fopen(path, "w");
  if (!out) {
    zx_error("cannot create ZX module profile: %s", path);
  }
  fputs("trace\tpid\ttid\tstart_ns\twall_ns\tcpu_ns\tself_ns\tself_cpu_"
        "ns\tallocations\tbytes\tcopied\tmodule\toperation\ttier\n",
        out);
  uint32_t incomplete = 0;
  long pid = (long)getpid();
  for (uint32_t i = 1; i <= trace->used; ++i) {
    ZxModuleSpan *span = trace->spans + i;
    if (!span->complete) {
      ++incomplete;
      continue;
    }
    fprintf(out,
            "1\t%ld\t%ld\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64 "\t%" PRIu64
            "\t%" PRIu64 "\t%" PRIu64 "\t-\t",
            pid, pid, span->start, span->total.wall, span->total.cpu, span->self.wall,
            span->self.cpu, span->self.objects, span->self.bytes);
    if (span->function < profile->count) {
      ZxFunction *f = r->program.functions + span->function;
      profile_name(out, r, r->program.modules[f->module].id);
      fputc('\t', out);
      profile_name(out, r, f->name);
    } else {
      fputs("loaded\tfn", out);
    }
    fprintf(out, "#%u\t%s\n", span->function, span->tier);
  }
  fprintf(out, "# dropped=%" PRIu64 " incomplete=%u\n", trace->dropped, incomplete);
  if (ferror(out) || fclose(out)) {
    zx_error("cannot finish ZX module profile: %s", path);
  }
  free(trace);
}

static void write_heap_profile(const char *path, ZxHeapProfile *profile) {
  zx_profile_allocations(profile, profile->runtime);
  FILE *out = fopen(path, "w");
  if (!out) {
    zx_error("cannot create ZX heap profile: %s", path);
  }
  int n = fprintf(out,
                  "{\"schema\":1,\"allocated_objects\":%" PRIu64
                  ",\"accounted_bytes\":%" PRIu64 ",\"peak_objects\":%" PRIu64
                  ",\"end_objects\":%zu,\"collections\":%" PRIu64 ",\"gc_ns\":%" PRIu64
                  ",\"longest_gc_ns\":%" PRIu64 "}\n",
                  profile->objects, profile->bytes, profile->peak,
                  profile->runtime->heap_count - zx_runs_unused(profile->runtime),
                  profile->collections, profile->pause, profile->max_pause);
  if (fclose(out) || n < 0) {
    zx_error("cannot finish ZX heap profile: %s", path);
  }
}

static void write_profile(const char *path, ZxExecutionProfile *profile) {
  FILE *out = fopen(path, "w");
  if (!out) {
    zx_error("cannot create ZX execution profile: %s", path);
  }
  fputs("function_id\tinterpreted\tcompiled\n", out);
  for (uint32_t i = 0; i < profile->count; i++) {
    const ZxEntryCounts *counts = &profile->entries[i];
    if (counts->interpreted || counts->compiled) {
      fprintf(out, "%u\t%" PRIu64 "\t%" PRIu64 "\n", i, counts->interpreted,
              counts->compiled);
    }
  }
  fprintf(out, "loaded\t%" PRIu64 "\t%" PRIu64 "\n", profile->loaded.interpreted,
          profile->loaded.compiled);
  if (ferror(out) || fclose(out)) {
    zx_error("cannot finish ZX execution profile: %s", path);
  }
}
#endif
#ifdef _WIN32
#include "../platform/windows/host.h"
#else
#include "platform/posix/image.h"
#endif

void zx_host_prepare(ZxRuntime *);
#ifdef ZIRAN_UI
#include "ui.h"
void zx_view_prepare(ZxRuntime *);
#endif

static void print_json(ZxRuntime *runtime, ZxValue value) {
  if (value.type != ZX_VOID) {
    char *text = zx_to_utf8(runtime, zx_launch_json(runtime, value));
    puts(text);
    free(text);
  }
}

static void wait_us(unsigned delay) {
#ifdef _WIN32
  Sleep((delay + 999) / 1000);
#else
  usleep(delay);
#endif
}

#if defined(__linux__) && defined(ZX_STANDALONE)
static int image_argument(const char *path) {
  size_t length = strlen(path);
  return length >= 3 && !strcmp(path + length - 3, ".zx");
}

/* The installed commands name this same executable. Only the chooser and
   SDK commands need to start another process. */
static int desktop_arguments(int *argc, char ***argv, char **picked) {
  char **args = *argv;
  const char *slash = strrchr(args[0], '/');
  const char *command = slash ? slash + 1 : args[0];
  int alias = !strcmp(command, "zx");
  if (!alias && strcmp(command, "zx-runner")) {
    return 1;
  }
  if (*argc == 1) {
    FILE *chooser = popen("zenity --file-selection --title='Open a ZX program' "
                          "--file-filter='ZX programs | *.zx'",
                          "r");
    if (!chooser) {
      perror("zenity");
      return -1;
    }
    size_t capacity = 0;
    ssize_t length = getdelim(&picked[1], &capacity, 0, chooser);
    if (pclose(chooser) || length <= 0) {
      free(picked[1]);
      return 0;
    }
    if (picked[1][length - 1] == '\n') {
      picked[1][length - 1] = 0;
    }
    picked[0] = args[0];
    *argv = picked;
    *argc = 2;
  } else if (alias && args[1][0] != '-' && !image_argument(args[1])) {
    if (*argc >= 3 && !strcmp(args[1], "run") && image_argument(args[2])) {
      args[1] = args[0];
      *argv = args + 1;
      --*argc;
    } else {
      args[0] = "ziran";
      execvp(args[0], args);
      perror("ziran");
      return -1;
    }
  }
  const char *identity = getenv("ZIRAN_DESKTOP_ID");
  if (!identity || !*identity) {
    setenv("ZIRAN_DESKTOP_ID", "org.ziran_lang.zx", 1);
  }
  return 1;
}
#endif

#ifdef _WIN32
static int ziran_main(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
#if defined(__linux__) && defined(ZX_STANDALONE)
  char *picked[3] = {0};
  if (argc > 0 && !getenv(ZIRAN_RUN_IMAGE_FD)) {
    int ready = desktop_arguments(&argc, &argv, picked);
    if (ready <= 0) {
      return ready < 0 ? 1 : 0;
    }
  }
#endif
#ifdef ZIRAN_POSIX_RUNNER
  /* Hide app switches from the runner parser only. Keep process argv intact. */
  if (argc > 0 && (getenv(ZIRAN_RUN_IMAGE_FD) || getenv(ZIRAN_RUN_CONFIG_FD))) {
    argc = 1;
  }
#endif
  ZxRuntime runtime = {0};
  ZxLaunchArgs launch = zx_launch_args(argc, argv);
  const char *name = launch.name, *arguments = launch.arguments;
  int list = launch.list;
  if (argc > 1 && !strcmp(argv[1], "--help")) {
    puts("usage: ziran-run [--exports | --call NAME JSON_ARRAY] "
#ifdef ZIRAN_CONFIGURABLE_RUNNER
         "[--config FILE] "
#endif
#ifdef ZIRAN_POSIX_RUNNER
         "[--embed-parent WINDOW] "
#endif
         "IMAGE.zx [ARGUMENT...]");
    return 0;
  }
  if (launch.consumed < 0) {
    zx_error("usage: ziran-run --call NAME JSON_ARRAY IMAGE.zx");
  }
  argc -= launch.consumed;
  argv += launch.consumed;
#ifdef ZIRAN_POSIX_RUNNER
  const char *heap_path = getenv("ZIRAN_HEAP_PROFILE");
  ZxHeapProfile heap_profile = {.runtime = &runtime};
  const char *module_path = getenv("ZIRAN_MODULE_PROFILE");
  int modules = module_path && *module_path;
  if (modules || (heap_path && *heap_path)) {
    zx_heap_profile = &heap_profile;
  }
  const char *cpu_path = getenv("ZIRAN_CPU_PROFILE");
  if (cpu_path && *cpu_path) {
    cpu_profile_start();
  }
#endif
#ifdef ZIRAN_CONFIGURABLE_RUNNER
  RunProviders providers = zx_run_image_load(&runtime, argc, argv);
#else
  if (argc < 2) {
    zx_error("usage: ziran-run IMAGE.zx");
  }
  zx_posix_load_image(&runtime, open(argv[1], O_RDONLY), argv[1], NULL);
#endif
  ZxProgram *program = &runtime.program;
#ifdef ZX_STANDALONE
  /* The answer depends on the code of the root module's initializer. */
  zx_ready_function(&runtime, program->modules[program->root].init);
  if (!name && zx_image_is_library(&runtime)) {
    list = 1;
  }
#endif
#ifdef ZIRAN_POSIX_RUNNER
  const char *jit = getenv("ZIRAN_ZX01_JIT");
#ifdef ZX_TRACE_LLVM
  ZxLoopCompiler compiler = {.runtime = &runtime};
  int report_jit = jit && !strcmp(jit, "profile");
#endif
  if (jit && *jit && strcmp(jit, "0")) {
    if (strcmp(jit, "1") && strcmp(jit, "profile")) {
      zx_error("ZIRAN_ZX01_JIT expects 0, 1 or profile");
    }
    if (providers.aot) {
      zx_error("the loop JIT requires direct ZX01 execution");
    }
#ifdef ZX_TRACE_LLVM
    zx_loop_open(&compiler);
    zx_loop_compiler = &compiler;
#else
    zx_error("the ZX01 LLVM loop JIT requires the Linux host compiler");
#endif
  }
  const char *profile_path = getenv("ZIRAN_EXECUTION_PROFILE");
  ZxExecutionProfile profile = {.runtime = &runtime, .count = program->function_count};
  int collect_entries = profile_path && *profile_path;
#ifdef __linux__
  const char *training = getenv("ZIRAN_ZX01_TRAIN");
  if (training) {
    if (!*training || !providers.aot || list) {
      zx_error("ZIRAN_ZX01_TRAIN requires a path and a running ZX01 AOT package");
    }
    if (collect_entries && !strcmp(training, profile_path)) {
      zx_error("use separate paths for ZX01 training and execution profiles");
    }
    collect_entries = 1;
  }
#endif
  if (modules) {
    if ((profile_path && !strcmp(module_path, profile_path)) ||
        (heap_path && !strcmp(module_path, heap_path)) ||
        (cpu_path && !strcmp(module_path, cpu_path))
#ifdef __linux__
        || (training && !strcmp(module_path, training))
#endif
    ) {
      zx_error("use a separate path for the ZX module profile");
    }
    profile.trace = calloc(1, sizeof *profile.trace);
    if (!profile.trace) {
      zx_error("cannot allocate ZX module profile");
    }
  }
  if (collect_entries || modules) {
    profile.entries =
        calloc(profile.count ? profile.count : 1, sizeof *profile.entries);
    if (!profile.entries) {
      zx_error("cannot allocate ZX execution profile");
    }
    zx_execution_profile = &profile;
  }
#endif
  if (list) {
    print_json(&runtime, zx_launch_exports(&runtime));
  } else {
    int view = !name && program->view >= 0;
    int (*show)(ZxRuntime *) = NULL;
    zx_host_prepare(&runtime);
#ifdef ZIRAN_UI
    zx_view_prepare(&runtime);
#ifdef ZIRAN_POSIX_RUNNER
    /* The runner's document keeps the timers and the window runs them. */
    zx_run_timers_take(&zx_ui_timers);
#endif
    show = zx_ui_run;
    /* A UI-dependent provider requires the platform exactly like a view
       function does; without a display the launch fails with a named
       error instead of running without the provider's UI. */
    if (providers.needs_view && !name) {
      view = 1;
    }
#elif defined(ZIRAN_CONFIGURABLE_RUNNER)
    // A callable export can depend on UI services without opening a window.
    if (program->view >= 0 || providers.needs_view) {
      show = zx_run_view_prepare(&runtime);
    }
#else
  if (view) {
    zx_error("this runner has no graphical host");
  }
#endif
#ifdef _WIN32
    zx_windows_runner_streams(view && show);
#endif
#ifdef ZIRAN_CONFIGURABLE_RUNNER
    zx_run_providers_prepare(&runtime, providers);
#endif
#if defined(ZIRAN_POSIX_RUNNER) && defined(ZIRAN_CONFIGURABLE_RUNNER) &&               \
    defined(__linux__) && !defined(__ANDROID__)
    /* Profiles count in the ordinary interpreter. */
    if (!zx_execution_profile && !cpu_path && !(jit && *jit && strcmp(jit, "0"))) {
      zx_run_code_begin(&runtime, &providers);
    }
#endif
#ifdef ZIRAN_PREPARE_SERVICES
    ZIRAN_PREPARE_SERVICES(&runtime, NULL);
#endif
    if (name) {
      zx_launch_call_json(&runtime, zx_utf8(&runtime, name),
                          zx_utf8(&runtime, arguments));
    } else {
#if defined(ZIRAN_UI)
      if (view && show) {
        zx_ui_take_over(&runtime);
      }
#elif defined(ZIRAN_CONFIGURABLE_RUNNER)
      if (view && show) {
        zx_run_view_take_over(&runtime);
      }
#endif
      zx_start(&runtime);
    }
    if (view && show) {
      show(&runtime);
    } else {
#ifdef ZIRAN_POSIX_RUNNER
      zx_launch_drain(&runtime, wait_us, zx_run_html_timers, zx_run_html_active);
#elif defined(ZIRAN_CONFIGURABLE_RUNNER)
      zx_launch_drain(&runtime, wait_us, NULL, zx_run_html_active);
#else
    zx_launch_drain(&runtime, wait_us, NULL, NULL);
#endif
      ZxValue result = zx_launch_result(&runtime);
      if (name) {
        print_json(&runtime, result);
      }
    }
  }
#ifdef ZIRAN_POSIX_RUNNER
  if (cpu_path && *cpu_path) {
    cpu_profile_finish(cpu_path);
  }
  if (zx_heap_profile) {
    zx_heap_profile = NULL;
    if (heap_path && *heap_path) {
      write_heap_profile(heap_path, &heap_profile);
    }
  }
  if (zx_execution_profile) {
    zx_execution_profile = NULL;
    if (profile_path && *profile_path) {
      write_profile(profile_path, &profile);
    }
#ifdef __linux__
    if (training && !runtime.exit_status) {
      write_training(training, &profile, providers.aot_digest);
    }
#endif
    if (modules) {
      write_module_profile(module_path, &profile);
    }
    free(profile.entries);
  }
#endif
  int status = runtime.exit_status;
#if defined(ZIRAN_POSIX_RUNNER) && defined(ZIRAN_CONFIGURABLE_RUNNER) &&               \
    defined(__linux__) && !defined(__ANDROID__)
  zx_run_code_end();
#endif
#ifdef ZX_TRACE_LLVM
  if (zx_loop_compiler) {
    zx_loop_finish(&compiler);
  }
#endif
  zx_dispose(&runtime);
#ifdef ZX_TRACE_LLVM
  if (zx_loop_compiler) {
    zx_loop_compiler = NULL;
    free(compiler.output);
    zx_loop_worker_drop(compiler.worker);
    if (report_jit) {
      fprintf(stderr,
              "ZX01 LLVM JIT attempts=%u compiled=%u bytes=%u compile_ns=%" PRIu64
              " entries=%" PRIu64 " iterations=%" PRIu64 "\n",
              compiler.attempts, compiler.compiled, compiler.bytes, compiler.compile_ns,
              compiler.entries, compiler.iterations);
    }
  }
#endif
#ifdef ZIRAN_CONFIGURABLE_RUNNER
  zx_run_providers_dispose(providers);
#endif
  return status;
}

#ifdef _WIN32
#include "platform/windows/entry.h"
#endif
