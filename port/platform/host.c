/* Logging, the run's options and its end (port/include/port/host.h). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <execinfo.h>
#include <signal.h>
#endif

#include <audio.h>
#include <port/host.h>
#include <port/platform.h>
#include <port/stubs.h>
#include <port/gameplay.h>

#ifdef PORT_STATE_COMPARE
void port_state_close(void);
#endif

PortOptions port_options;
unsigned int port_vblank_count;

void port_vlog(const char *format, va_list args) {
    vfprintf(stderr, format, args);
    fflush(stderr);
}

void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    port_vlog(format, args);
    va_end(args);
}

/* The call stack, as offsets into the program: llvm-symbolizer --obj=<program>
 * --adjust-vma=<its image base> (0x140000000 on Windows), or addr2line, names them. */
void port_backtrace(void) {
    void *frames[32];
    int count;
#ifdef _WIN32
    char *base = (char *)GetModuleHandleA(NULL);

    count = RtlCaptureStackBackTrace(1, 32, frames, NULL);
#else
    char *base = NULL;

    count = backtrace(frames, 32);
#endif
    port_log("[port] backtrace (program offsets):");
    for (int i = 0; i < count; i++) {
        port_log(" 0x%llx", (unsigned long long)((char *)frames[i] - base));
    }
    port_log("\n");
}

/* A crash: what and where, the call stack and the stub counts, then the process ends. */
#ifdef _WIN32
static LONG WINAPI on_crash(EXCEPTION_POINTERS *info) {
    char *base = (char *)GetModuleHandleA(NULL);

    port_log("[port] crash: exception 0x%08lx at program offset 0x%llx (data address 0x%llx)\n",
        info->ExceptionRecord->ExceptionCode,
        (unsigned long long)((char *)info->ExceptionRecord->ExceptionAddress - base),
        info->ExceptionRecord->NumberParameters > 1
            ? (unsigned long long)info->ExceptionRecord->ExceptionInformation[1] : 0ull);
    port_exit(3, "crashed");
}
#else
static void on_crash(int sig) {
    port_log("[port] crash: signal %d\n", sig);
    port_exit(3, "crashed");
}
#endif

void port_install_crash_handler(void) {
#ifdef _WIN32
    SetUnhandledExceptionFilter(on_crash);
#else
    signal(SIGSEGV, on_crash);
    signal(SIGBUS, on_crash);
    signal(SIGFPE, on_crash);
    signal(SIGILL, on_crash);
#endif
}

_Noreturn void port_exit(int code, const char *why) {
    port_log("[port] exit %d after %u vblanks: %s\n", code, port_vblank_count, why);
    if (code != 0) {
        port_backtrace();
    }
    port_stubs_report();
    port_snd_footsteps_report();
    audio_shutdown(); /* before SDL quits: the audio device is SDL's */
    platform_shutdown();
#ifdef PORT_STATE_COMPARE
    port_state_close();
#endif
    fflush(stdout);
    fflush(stderr);
    exit(code);
}
