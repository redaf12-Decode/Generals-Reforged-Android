/*
 * AndroidCrashLog.cpp - a fatal-signal report from before the engine starts.
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * SDLActivity loads libgenerals.so and calls SDL_main; a fault in an ELF constructor, in JNI_OnLoad
 * or early in SDL_main happens before the engine's own CrashHandlerPosix can install, and on stock
 * Android the only record is a tombstone the player cannot read.  This constructor installs a
 * signal-safe handler at dlopen time and writes crash.log in the app's private files directory,
 * which the launcher can read and share without adb, root or a second device.
 *
 * Only async-signal-safe calls are used after the signal: open/write/fsync/close/rename/raise/
 * sigaction/gettid/time.  No malloc, no stdio, no JNI, no engine logging, no locks.  The previous
 * handler is restored and the signal re-raised, so the OS tombstone is still produced.
 */

#if defined(__ANDROID__)

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#ifndef ZH_BUILD_COMMIT
#define ZH_BUILD_COMMIT "unknown"
#endif

namespace {

const int kSignals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
const int kSignalCount = (int)(sizeof(kSignals) / sizeof(kSignals[0]));

char s_crashPath[256];
char s_previousPath[256];
struct sigaction s_previous[NSIG];
volatile sig_atomic_t s_handling = 0;
char s_altStack[64 * 1024];

struct Line {
    char text[512];
    size_t length;
    Line() : length(0) { text[0] = 0; }
    void add(const char *value) {
        while (value != NULL && *value != 0 && length + 1 < sizeof(text)) {
            text[length++] = *value++;
        }
        text[length] = 0;
    }
    void addChar(char value) {
        if (length + 1 < sizeof(text)) {
            text[length++] = value;
            text[length] = 0;
        }
    }
    void addHex(uint64_t value) {
        static const char hex[] = "0123456789abcdef";
        char digits[16];
        int count = 0;
        do {
            digits[count++] = hex[value & 15];
            value >>= 4;
        } while (value != 0 && count < 16);
        add("0x");
        while (count > 0) {
            addChar(digits[--count]);
        }
    }
    void addDecimal(uint64_t value) {
        char digits[20];
        int count = 0;
        do {
            digits[count++] = (char)('0' + value % 10);
            value /= 10;
        } while (value != 0 && count < 20);
        while (count > 0) {
            addChar(digits[--count]);
        }
    }
};

void writeAll(int fd, const char *text, size_t length) {
    while (fd >= 0 && length > 0) {
        const ssize_t written = write(fd, text, length);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        }
        text += written;
        length -= (size_t)written;
    }
}

void emit(int fd, const Line &line) {
    writeAll(fd, line.text, line.length);
}

void emitLine(int fd, const char *text) {
    writeAll(fd, text, strlen(text));
}

const char *signalName(int signal) {
    switch (signal) {
        case SIGSEGV: return "SIGSEGV";
        case SIGBUS: return "SIGBUS";
        case SIGILL: return "SIGILL";
        case SIGFPE: return "SIGFPE";
        case SIGABRT: return "SIGABRT";
        case SIGTRAP: return "SIGTRAP";
        default: return "signal";
    }
}

/** The package name before ':' in /proc/self/cmdline, or the known package when unavailable. */
void readPackage(char *out, size_t size) {
    out[0] = 0;
    int fd = open("/proc/self/cmdline", O_RDONLY);
    if (fd >= 0) {
        char buffer[256];
        ssize_t got = read(fd, buffer, sizeof(buffer) - 1);
        close(fd);
        if (got > 0) {
            buffer[got] = 0;
            size_t length = 0;
            while (length < (size_t)got && buffer[length] != ':' && buffer[length] != 0) {
                ++length;
            }
            if (length > 0 && length < size) {
                memcpy(out, buffer, length);
                out[length] = 0;
            }
        }
    }
    if (out[0] == 0) {
        const char *fallback = "io.github.olcayseygan.ZeroHourReforged";
        size_t length = strlen(fallback);
        if (length >= size) {
            length = size - 1;
        }
        memcpy(out, fallback, length);
        out[length] = 0;
    }
}

void makePath(char *out, size_t size, const char *leaf) {
    char package[160];
    readPackage(package, sizeof(package));
    const unsigned int user = (unsigned int)(getuid() / 100000);
    // /data/user/<user>/<package>/files/<leaf>
    char buffer[256];
    size_t at = 0;
    const char *prefix = "/data/user/";
    while (*prefix && at + 1 < sizeof(buffer)) buffer[at++] = *prefix++;
    char number[12];
    int digits = 0;
    unsigned int value = user;
    do { number[digits++] = (char)('0' + value % 10); value /= 10; } while (value != 0);
    while (digits > 0 && at + 1 < sizeof(buffer)) buffer[at++] = number[--digits];
    const char *middle = "/";
    while (*middle && at + 1 < sizeof(buffer)) buffer[at++] = *middle++;
    for (const char *p = package; *p && at + 1 < sizeof(buffer); ++p) buffer[at++] = *p;
    const char *tail = "/files/";
    while (*tail && at + 1 < sizeof(buffer)) buffer[at++] = *tail++;
    for (const char *p = leaf; *p && at + 1 < sizeof(buffer); ++p) buffer[at++] = *p;
    buffer[at] = 0;
    if (at >= size) at = size - 1;
    memcpy(out, buffer, at);
    out[at] = 0;
}

void handler(int signo, siginfo_t *info, void *context) {
    if (s_handling != 0) {
        _exit(128 + signo);
    }
    s_handling = 1;

    const int fd = open(s_crashPath, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        Line line;
        line.add("=== Zero Hour Reforged native crash ===\n");
        emit(fd, line);

        line = Line();
        line.add("timestamp=");
        line.addDecimal((uint64_t)time(NULL));
        line.add("\n");
        emit(fd, line);

        line = Line();
        line.add("signal=");
        line.addDecimal((uint64_t)signo);
        line.add(" (");
        line.add(signalName(signo));
        line.add(")\n");
        emit(fd, line);

        line = Line();
        line.add("code=");
        line.addDecimal((uint64_t)(info != NULL ? info->si_code : 0));
        line.add("\n");
        emit(fd, line);

        line = Line();
        line.add("fault_address=");
        line.addHex((uint64_t)(info != NULL ? (uintptr_t)info->si_addr : 0));
        line.add("\n");
        emit(fd, line);

        line = Line();
        line.add("pid=");
        line.addDecimal((uint64_t)getpid());
        line.add(" thread=");
        line.addDecimal((uint64_t)syscall(SYS_gettid));
        line.add("\n");
        emit(fd, line);

        line = Line();
        line.add("build=");
        line.add(ZH_BUILD_COMMIT);
        line.add("\n");
        emit(fd, line);

#if defined(__aarch64__)
        if (context != NULL) {
            const ucontext_t *uc = (const ucontext_t *)context;
            line = Line();
            line.add("pc=");
            line.addHex((uint64_t)uc->uc_mcontext.pc);
            line.add(" lr=");
            line.addHex((uint64_t)uc->uc_mcontext.regs[30]);
            line.add(" sp=");
            line.addHex((uint64_t)uc->uc_mcontext.sp);
            line.add("\n");
            emit(fd, line);
        }
#elif defined(__x86_64__)
        if (context != NULL) {
            const ucontext_t *uc = (const ucontext_t *)context;
            line = Line();
            line.add("pc=");
            line.addHex((uint64_t)uc->uc_mcontext.gregs[REG_RIP]);
            line.add(" sp=");
            line.addHex((uint64_t)uc->uc_mcontext.gregs[REG_RSP]);
            line.add("\n");
            emit(fd, line);
        }
#endif

        emitLine(fd, "=== end native crash ===\n");
        fsync(fd);
        close(fd);
    }

    // Chain to whatever was installed before (the engine's handler, or the platform's), then let
    // the signal kill the process so Android still writes its tombstone.
    struct sigaction previous;
    memset(&previous, 0, sizeof(previous));
    if (sigaction(signo, NULL, &previous) == 0) {
        if (previous.sa_flags & SA_SIGINFO) {
            if (previous.sa_sigaction != NULL && previous.sa_sigaction != handler) {
                previous.sa_sigaction(signo, info, context);
            }
        } else if (previous.sa_handler == SIG_IGN) {
            _exit(128 + signo);
        } else if (previous.sa_handler != SIG_DFL && previous.sa_handler != SIG_IGN
                && previous.sa_handler != NULL) {
            previous.sa_handler(signo);
        }
    }
    ::signal(signo, SIG_DFL);
    raise(signo);
    _exit(128 + signo);
}

__attribute__((constructor(101)))
void installAndroidCrashLog() {
    makePath(s_crashPath, sizeof(s_crashPath), "crash.log");
    makePath(s_previousPath, sizeof(s_previousPath), "crash-prev.log");

    // Preserve a real crash from the previous process before adding this process's record.  The
    // old constructor renamed crash.log on every library load, so a 250-restart loop left only two
    // "library loaded" lines and destroyed the actual cause.  A log with no crash record is kept
    // and appended to; only a genuine crash is rotated to crash-prev.log.
    bool hasCrash = false;
    int check = open(s_crashPath, O_RDONLY);
    if (check >= 0) {
        char buffer[8192];
        const ssize_t got = read(check, buffer, sizeof(buffer) - 1);
        close(check);
        if (got > 0) {
            buffer[got] = 0;
            hasCrash = strstr(buffer, "native crash") != NULL
                    || strstr(buffer, "Java crash") != NULL;
        }
    }
    if (hasCrash) {
        unlink(s_previousPath);
        rename(s_crashPath, s_previousPath);
    }

    stack_t stack;
    memset(&stack, 0, sizeof(stack));
    stack.ss_sp = s_altStack;
    stack.ss_size = sizeof(s_altStack);
    stack.ss_flags = 0;
    sigaltstack(&stack, NULL);

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = handler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (int i = 0; i < kSignalCount; ++i) {
        sigaction(kSignals[i], &action, &s_previous[kSignals[i]]);
    }

    // A load-time signpost: if crash.log stops after this line, the fault happened between the
    // library's constructors and the engine's first own log line.  Append, never replace.
    const int fd = open(s_crashPath, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        Line line;
        line.add("=== Zero Hour Reforged native library loaded === build=");
        line.add(ZH_BUILD_COMMIT);
        line.add(" pid=");
        line.addDecimal((uint64_t)getpid());
        line.add("\n");
        emit(fd, line);
        fsync(fd);
        close(fd);
    }
}

}  // namespace

/** Append one startup stage to crash.log.  Called from the native main thread only; never from a
 *  signal handler, which must stay async-signal-safe. */
extern "C" void AndroidCrashLogLine(const char *text) {
    if (text == NULL || text[0] == 0)
        return;
    const int fd = open(s_crashPath, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0)
        return;
    writeAll(fd, text, strlen(text));
    fsync(fd);
    close(fd);
}

#endif  // __ANDROID__
