/*
 * Checks what Esc and the close button do in message boxes.
 *
 * A message box with only an OK button returns IDOK. "Yes, No" and "Abort, Retry, Ignore" have no answer that
 * means Cancel: Esc does nothing there, and the close button is disabled. Wine returned IDCANCEL in all of them.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o msgbox.exe test_message_box_cancel.c -luser32
 * Run:   wine msgbox.exe
 * Exit code: 0 = passed, 1 = failed.
 */
#include <windows.h>
#include <stdio.h>

#define TITLE "SWL message box"
#define STILL_OPEN 99

enum action { ESC, SYSTEM_CLOSE, WINDOW_CLOSE };
static const char *const action_names[] = { "Esc", "SC_CLOSE", "WM_CLOSE" };

static DWORD CALLBACK press( void *arg )
{
    enum action action = (enum action)(INT_PTR)arg;
    HWND box = 0, child;
    int i;

    for (i = 0; i < 2000 && !box; i++)
    {
        Sleep( 10 );
        box = FindWindowA( "#32770", TITLE );
    }
    if (!box) return 1;
    while (!IsWindowVisible( box )) Sleep( 10 );
    Sleep( 50 );
    child = GetWindow( box, GW_CHILD );
    if (action == ESC) PostMessageA( child, WM_KEYDOWN, VK_ESCAPE, 0x10001 );
    else if (action == SYSTEM_CLOSE) PostMessageA( box, WM_SYSCOMMAND, SC_CLOSE, 0 );
    else PostMessageA( box, WM_CLOSE, 0, 0 );

    for (i = 0; i < 30 && IsWindow( box ); i++) Sleep( 10 );
    if (IsWindow( box ))
    {
        EndDialog( box, STILL_OPEN );
        PostMessageA( box, WM_NULL, 0, 0 );
    }
    return 0;
}

int main(void)
{
    static const struct { UINT type; const char *name; int expected; } tests[] =
    {
        { MB_OK, "OK", IDOK },
        { MB_OKCANCEL, "OK, Cancel", IDCANCEL },
        { MB_YESNO, "Yes, No", STILL_OPEN },
        { MB_YESNOCANCEL, "Yes, No, Cancel", IDCANCEL },
        { MB_RETRYCANCEL, "Retry, Cancel", IDCANCEL },
        { MB_ABORTRETRYIGNORE, "Abort, Retry, Ignore", STILL_OPEN },
        { MB_CANCELTRYCONTINUE, "Cancel, Try Again, Continue", IDCANCEL },
    };
    unsigned int i, action, failed = 0;

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        for (action = ESC; action <= WINDOW_CLOSE; action++)
        {
            HANDLE thread = CreateThread( NULL, 0, press, (void *)(INT_PTR)action, 0, NULL );
            int ret = MessageBoxA( 0, "Text", TITLE, tests[i].type );

            WaitForSingleObject( thread, 5000 );
            CloseHandle( thread );
            if (ret == tests[i].expected) continue;
            printf( "FAILED: %s with %s: result %d instead of %d\n", action_names[action], tests[i].name, ret,
                    tests[i].expected );
            failed++;
        }
    }
    if (!failed) printf( "ok: Esc and the close button in %u kinds of message boxes\n", i );
    return failed != 0;
}
