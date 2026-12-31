#ifdef __linux__
#define _GNU_SOURCE
#include "hot_code.h"
#include "heap.h"
#include "native_abi.h"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum {
  /* A library of a few functions takes about a second to compile, one of all
     busy functions many. Small ones in turn follow what the program does. Once
     it stays the same, one library of all replaces them: functions call others
     of their own library directly. */
  HOT_FUNCTIONS = 8,
  HOT_ROUNDS = 24
};

/* A program that is over sooner never pays for the compiler. */
static const double HOT_AFTER_SECONDS = 1;
static const double HOT_LOOK_SECONDS = 0.5;
/* A second of interpreting is one to two billion steps. Less than a tenth of
   the time is not worth another library. */
static const double HOT_WORK_PER_SECOND = 1e8;
/* Compiled functions save nothing worth writing a file for in a shorter launch. */
static const double HOT_LAUNCH_SECONDS = 0.01;
/* The time to add up again before another try, when no library came of the last one. */
static const double HOT_RETRY_SECONDS = 60;

/* Work for the thread that waits for the compiler. Writing files, starting a process
 * and loading a library each stop their thread for many milliseconds, which would show
 * as a missed frame. Only DONE is shared while it runs. */
typedef struct {
  char image[PATH_MAX], profile[PATH_MAX], staged[PATH_MAX], library[PATH_MAX];
  char others[16], why[256];
  unsigned char *chosen;
  void *handle;
  int file;
  atomic_int done;
} HotJob;

static struct {
  ZxRuntime *runtime;
  int image, libraries, rounds, joining, compiling;
  HotJob job;
  double after, next, since, join; /* Seconds of processor time. */
  double *before; /* The work of each function when it was last looked at. */
  unsigned char *asked;
  char digest[65], *library, *program;
  pid_t process;
  pthread_t thread;
} hot;

static void hot_stop(void) {
  zx_steps_busy = NULL;
  if (hot.image >= 0) {
    close(hot.image);
    hot.image = -1;
  }
  free(hot.before);
  free(hot.asked);
  hot.before = NULL;
  hot.asked = NULL;
}

/* aot-KEY.so, aot-KEY.so.1 and so on, in the order they were made. */
static int hot_path(char *path, const char *end) {
  char part[16] = "";
  if (hot.libraries) {
    snprintf(part, sizeof part, ".%d", hot.libraries);
  }
  return snprintf(path, PATH_MAX, "%s%s%s", hot.library, part, end) < PATH_MAX;
}

/* A library that does not fit leaves the program as it is: interpreted. It goes, so
 * that a new one takes its place. Whoever sets ZIRAN_HOT_CODE wants to know why. */
static int hot_refused(const char *path, const char *why) {
  unlink(path);
  if (getenv("ZIRAN_HOT_CODE")) {
    fprintf(stderr, "ziran: compiled functions %s are not used: %s\n", path, why);
  }
  return 0;
}

/* Takes a library from its file into the job. */
static void hot_open(HotJob *job) {
  /* The loader takes a second library of the same name for the first one. The
     descriptor stays open, so its name stays unique. */
  char name[64];
  job->handle = NULL;
  job->file = open(job->library, O_RDONLY | O_CLOEXEC);
  if (job->file < 0) {
    snprintf(job->why, sizeof job->why, "%s", strerror(errno));
    return;
  }
  snprintf(name, sizeof name, "/proc/self/fd/%d", job->file);
  job->handle = dlopen(name, RTLD_NOW | RTLD_LOCAL);
  if (!job->handle) {
    const char *why = dlerror();
    snprintf(job->why, sizeof job->why, "%s", why ? why : "not a library");
    close(job->file);
  }
}

static int hot_bind(HotJob *job) {
  if (!job->handle) {
    return hot_refused(job->library, job->why);
  }
  int (*bind)(ZxRuntime *, const char *, const uint32_t *, size_t) =
      dlsym(job->handle, "zx_bind_hot_v1");
  if (!bind ||
      !bind(hot.runtime, hot.digest, zx_native_layout, sizeof zx_native_layout)) {
    dlclose(job->handle);
    close(job->file);
    return hot_refused(job->library, "made for another image or runner");
  }
  hot.libraries++;
  return 1;
}

static int hot_order(const void *a, const void *b) {
  const double *x = a, *y = b;
  return (x[1] < y[1]) - (x[1] > y[1]);
}

/* Chooses the functions that did most of the interpreted work since the last
 * library. Returns 0 when that took only a small part of the time. */
static int hot_choose(unsigned char *chosen, double seconds) {
  uint32_t count = hot.runtime->program.function_count;
  double(*work)[2] = malloc(count * sizeof *work), total = 0, seen = 0;
  if (!work) {
    return 0;
  }
  for (uint32_t i = 0; i < count; i++) {
    double all = hot.asked[i] ? 0 : zx_steps_work(hot.runtime, i);
    work[i][0] = i;
    work[i][1] = all > hot.before[i] ? all - hot.before[i] : 0;
    total += work[i][1];
  }
  int enough = total >= HOT_WORK_PER_SECOND * seconds;
  if (enough) {
    qsort(work, count, sizeof *work, hot_order);
    for (uint32_t i = 0; i < count && i < HOT_FUNCTIONS && seen < total * 0.95; i++) {
      uint32_t function = (uint32_t)work[i][0];
      chosen[function] = hot.asked[function] = 1;
      seen += work[i][1];
    }
    for (uint32_t i = 0; i < count; i++) {
      hot.before[i] = zx_steps_work(hot.runtime, i);
    }
  }
  free(work);
  return enough;
}

/* The chosen functions, in memory: the compiler's shell makes the file. */
static int hot_profile(const unsigned char *chosen) {
  int file = memfd_create("ziran-hot-profile", MFD_CLOEXEC);
  FILE *out = file < 0 ? NULL : fdopen(file, "w");
  if (!out) {
    if (file >= 0) {
      close(file);
    }
    return -1;
  }
  fprintf(out, "# ziran-native-counts-v1\n# image-sha256\t%s\nfunction_id\tentries\n",
          hot.digest);
  for (uint32_t i = 0; i < hot.runtime->program.function_count; i++) {
    fprintf(out, "%" PRIu32 "\t%d\n", i, chosen[i]);
  }
  int failed = fflush(out) || ferror(out);
  int kept = failed ? -1 : fcntl(file, F_DUPFD_CLOEXEC, 5);
  fclose(out);
  return kept;
}

/* The shell makes the inputs from the descriptors, renames a complete library only and
 * clears the inputs, also after this program has ended. A joined library takes the
 * first name and the place of the others. */
static pid_t hot_spawn(HotJob *job, int profile) {
  char *arguments[] = {"nice",
                       "-n",
                       "15",
                       "sh",
                       "-c",
                       "(umask 077; cat /proc/self/fd/3 >\"$2\" && "
                       "cat /proc/self/fd/4 >\"$3\") && "
                       "ZIRAN_ZX01_AOT_CACHE=0 ZIRAN_NATIVE_PROFILE=\"$3\" "
                       "\"$1\" build \"$2\" --target aot -o \"$4\" 3<&- 4<&- && "
                       "mv -f \"$4\" \"$5\"; status=$?; rm -f \"$2\" \"$3\" \"$4\"; "
                       "part=$6; while [ $status = 0 ] && [ $((part -= 1)) -gt 0 ]; do "
                       "rm -f \"$5.$part\"; done; exit $status",
                       "ziran-hot-code",
                       hot.program,
                       job->image,
                       job->profile,
                       job->staged,
                       job->library,
                       job->others,
                       NULL};
  posix_spawn_file_actions_t files;
  posix_spawnattr_t attributes;
  if (posix_spawn_file_actions_init(&files)) {
    return -1;
  }
  if (posix_spawnattr_init(&attributes)) {
    posix_spawn_file_actions_destroy(&files);
    return -1;
  }
  /* The waiting thread blocks signals. The compiler must not. */
  sigset_t none;
  sigemptyset(&none);
  pid_t child = -1;
  int image = fcntl(hot.image, F_DUPFD_CLOEXEC, 5);
  if (image < 0 || posix_spawnattr_setsigmask(&attributes, &none) ||
      posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK) ||
      posix_spawn_file_actions_addopen(&files, 0, "/dev/null", O_RDWR, 0) ||
      posix_spawn_file_actions_adddup2(&files, 0, 1) ||
      posix_spawn_file_actions_adddup2(&files, 0, 2) ||
      posix_spawn_file_actions_adddup2(&files, image, 3) ||
      posix_spawn_file_actions_adddup2(&files, profile, 4) ||
      posix_spawn_file_actions_addclosefrom_np(&files, 5) ||
      posix_spawnp(&child, "nice", &files, &attributes, arguments, environ)) {
    child = -1;
  }
  if (image >= 0) {
    close(image);
  }
  posix_spawnattr_destroy(&attributes);
  posix_spawn_file_actions_destroy(&files);
  return child;
}

static void *hot_work(void *data) {
  HotJob *job = data;
  int profile = hot_profile(job->chosen), status = 1;
  pid_t compiler = profile < 0 ? -1 : hot_spawn(job, profile), ended = -1;
  if (profile >= 0) {
    close(profile);
  }
  if (compiler > 0) {
    do {
      ended = waitpid(compiler, &status, 0);
    } while (ended < 0 && errno == EINTR);
    /* A program that waits for all its children may have taken the status. */
    if (ended < 0) {
      status = access(job->library, R_OK);
    }
  }
  if (!status) {
    hot_open(job);
  }
  /* Two for a library, or the reason why it does not load. */
  atomic_store(&job->done, status ? 1 : 2);
  return NULL;
}

/* Names the files of the next library, or of one that joins all PARTS. */
static int hot_files(HotJob *job, int parts) {
  char end[32];
  snprintf(end, sizeof end, ".%d.", (int)getpid());
  snprintf(job->others, sizeof job->others, "%d", parts);
  int fits = (parts ? snprintf(job->library, PATH_MAX, "%s", hot.library) < PATH_MAX
                    : hot_path(job->library, "")) &&
             hot_path(job->staged, end) &&
             snprintf(job->image, PATH_MAX, "%szx", job->staged) < PATH_MAX &&
             snprintf(job->profile, PATH_MAX, "%sprofile", job->staged) < PATH_MAX &&
             strlen(job->staged) + 3 <= PATH_MAX;
  if (fits) {
    strcat(job->staged, "so");
  }
  return fits;
}

/* Takes CHOSEN. */
static void hot_compile(unsigned char *chosen) {
  HotJob *job = &hot.job;
  int fits = hot_files(job, hot.joining ? hot.libraries : 0);
  job->chosen = chosen;
  atomic_store(&job->done, 0);
  pthread_t thread;
  sigset_t all, old;
  if (fits) {
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    hot.compiling = !pthread_create(&thread, NULL, hot_work, job);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
  }
  if (!hot.compiling) {
    free(chosen);
    hot_stop();
    return;
  }
  pthread_detach(thread);
}

/* Makes one library of everything compiled so far. */
static void hot_join(double used) {
  uint32_t count = hot.runtime->program.function_count;
  unsigned char *chosen = calloc(count, 1);
  if (!chosen) {
    return;
  }
  for (uint32_t i = 0; i < count; i++) {
    chosen[i] = hot.runtime->program.functions[i].native != NULL;
  }
  hot.joining = 1;
  hot.join = used * 2;
  hot_compile(chosen);
}

static void hot_look(ZxRuntime *r) {
  struct timespec clock;
  /* Workers have runtimes of their own. */
  if (r != hot.runtime || clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &clock)) {
    return;
  }
  double used = (double)clock.tv_sec + (double)clock.tv_nsec / 1e9;
  if (!hot.compiling) {
    if (used < hot.next) {
      return;
    }
    hot.next = used + HOT_LOOK_SECONDS;
    unsigned char *chosen = calloc(r->program.function_count, 1);
    if (chosen && hot_choose(chosen, used - hot.since)) {
      hot.since = used;
      hot_compile(chosen);
      return;
    }
    free(chosen);
    if (hot.libraries > 1 && used >= hot.join) {
      hot_join(used);
    }
    return;
  }
  int done = atomic_load(&hot.job.done);
  if (!done) {
    return;
  }
  free(hot.job.chosen);
  hot.job.chosen = NULL;
  hot.compiling = 0;
  if (hot.joining) {
    hot.libraries = 0;
    hot.joining = 0;
  }
  if (done == 1 || !hot_bind(&hot.job) || ++hot.rounds == HOT_ROUNDS) {
    hot_stop();
  }
}

/* What short launches leave for the next one: the seconds they took together, and a
 * byte for each function that one of them used. */
typedef struct {
  char magic[8];
  double seconds;
  unsigned char used[];
} HotSeen;

static const char hot_seen_magic[8] = "ZXSEEN1";

/* Adds what earlier launches left to SEEN. A file that is not whole counts as none. */
static void hot_seen_add(HotSeen *seen, const char *path, size_t size) {
  HotSeen *old = malloc(size);
  int file = open(path, O_RDONLY | O_CLOEXEC);
  if (old && file >= 0 && read(file, old, size) == (ssize_t)size &&
      !memcmp(old->magic, hot_seen_magic, sizeof old->magic) &&
      isfinite(old->seconds)) {
    seen->seconds += old->seconds;
    for (size_t i = 0; i < size - sizeof *old; i++) {
      seen->used[i] |= old->used[i];
    }
  }
  if (file >= 0) {
    close(file);
  }
  free(old);
}

/* Replaces the file at once, so another launch never reads half of it. */
static int hot_seen_store(const HotSeen *seen, const char *path, size_t size) {
  char staged[PATH_MAX];
  if (snprintf(staged, sizeof staged, "%s.%d", path, (int)getpid()) >= PATH_MAX) {
    return 0;
  }
  int file = open(staged, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (file < 0) {
    return 0;
  }
  int whole = write(file, seen, size) == (ssize_t)size;
  if (close(file) || !whole || rename(staged, path)) {
    unlink(staged);
    return 0;
  }
  return 1;
}

void zx_hot_code_end(void) {
  ZxRuntime *r = hot.runtime;
  int own = hot.process == getpid();
  hot.process = 0; /* Once. */
  /* A program that compiled something, or started with it, has what it needs. */
  if (!r || !own || !pthread_equal(hot.thread, pthread_self()) || hot.image < 0 ||
      hot.compiling || hot.libraries || hot.rounds) {
    return;
  }
  struct timespec clock;
  uint32_t count = r->program.function_count;
  size_t size = sizeof(HotSeen) + count;
  char path[PATH_MAX];
  if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &clock) ||
      snprintf(path, sizeof path, "%s.seen", hot.library) >= PATH_MAX) {
    return;
  }
  double used = (double)clock.tv_sec + (double)clock.tv_nsec / 1e9;
  HotSeen *seen = used < HOT_LAUNCH_SECONDS ? NULL : calloc(1, size);
  if (!seen) {
    return;
  }
  memcpy(seen->magic, hot_seen_magic, sizeof seen->magic);
  seen->seconds = used;
  for (uint32_t i = 0; i < count; i++) {
    seen->used[i] = zx_steps_entered(r, i) != 0;
  }
  hot_seen_add(seen, path, size);
  int enough = seen->seconds >= hot.after;
  if (enough) {
    seen->seconds = -HOT_RETRY_SECONDS;
  }
  /* Without the file every launch would start a compiler. */
  if (hot_seen_store(seen, path, size) && enough && hot_files(&hot.job, 0)) {
    int profile = hot_profile(seen->used);
    if (profile >= 0) {
      hot_spawn(&hot.job, profile);
      close(profile);
    }
  }
  free(seen);
}

void zx_hot_code_begin(ZxRuntime *r, int image, const char *digest, const char *library,
                       const char *compiler) {
  hot.runtime = r;
  hot.image = image;
  snprintf(hot.digest, sizeof hot.digest, "%s", digest);
  hot.library = strdup(library);
  hot.program = strdup(compiler);
  hot.before = calloc(r->program.function_count + 1, sizeof *hot.before);
  const char *after = getenv("ZIRAN_HOT_CODE");
  hot.asked = calloc(r->program.function_count + 1, 1);
  hot.after = after && atof(after) > 0 ? atof(after) : HOT_AFTER_SECONDS;
  hot.next = hot.after;
  hot.process = getpid();
  hot.thread = pthread_self();
  if (!hot.library || !hot.program || !hot.before || !hot.asked) {
    zx_error("out of memory");
  }
  while (hot_path(hot.job.library, "") && !access(hot.job.library, R_OK)) {
    hot_open(&hot.job);
    if (!hot_bind(&hot.job)) {
      break;
    }
  }
  zx_steps_busy = hot_look;
  atexit(zx_hot_code_end); /* A program can end the process itself. */
  if (hot.libraries > 1) {
    hot_join(1);
  }
}
#endif
