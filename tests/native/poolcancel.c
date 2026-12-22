/*
 * poolcancel.exe: cancelled thread pool work does not make the pool start needless threads.
 *
 * Wine counted cancelled callbacks as busy workers for good. Each parallel calculation in SOLIDWORKS cancels
 * some, so with time every small task started a new thread, up to 500. This test repeats such a calculation:
 * it never needs more threads than one round has callbacks.
 * Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o poolcancel.exe poolcancel.c
 */
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>

static volatile LONG calls;

static int thread_count(void)
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 entry = {sizeof(entry)};
    int count = 0;
    BOOL ok;

    for (ok = Thread32First(snapshot, &entry); ok; ok = Thread32Next(snapshot, &entry))
        if (entry.th32OwnerProcessID == GetCurrentProcessId()) count++;
    CloseHandle(snapshot);
    return count;
}

static void CALLBACK parallel(PTP_CALLBACK_INSTANCE instance, void *arg, PTP_WORK work)
{
    InterlockedIncrement(&calls);
    Sleep(1);
}

static LONG run_rounds(int rounds)
{
    LONG cancelled = 0;

    while (rounds--)
    {
        PTP_WORK work = CreateThreadpoolWork(parallel, NULL, NULL);
        LONG first = calls;
        int i;

        for (i = 0; i < 40; i++) SubmitThreadpoolWork(work);
        while (calls == first) Sleep(0);
        WaitForThreadpoolWorkCallbacks(work, TRUE); /* cancels what has not started */
        CloseThreadpoolWork(work);
        cancelled += 40 - (calls - first);
    }
    return cancelled;
}

int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 200, threads;
    LONG cancelled = run_rounds(rounds);

    threads = thread_count();
    printf("%d rounds, %ld callbacks cancelled, %d threads\n", rounds, cancelled, threads);
    if (!cancelled) { printf("skipped: nothing was cancelled\n"); return 0; }
    /* at most one thread for each callback of a round, plus the main thread and a few of Wine's own */
    printf("%s\n", threads <= 40 + 10 ? "all checks passed" : "FAIL: the number of threads grows with every round");
    return threads > 40 + 10;
}
