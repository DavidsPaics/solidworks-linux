/* The texts of the file dialogs (IFileDialog) when a program sets none, NULL or an empty text. On Windows
 * NULL always gives the dialog's own text. So does an empty title or file name label, but an empty text for
 * the OK button leaves the button blank. DriveWorksXpress passes an empty title.
 * Each dialog is opened for a moment and cancelled. The exit code is the number of failed checks.
 * Build: x86_64-w64-mingw32-gcc -O2 -o dlgtexts.exe dlgtexts.c -lole32 -luuid -luser32 */
#define COBJMACROS
#include <windows.h>
#include <shobjidl.h>
#include <stdio.h>
#include <wchar.h>

struct texts { WCHAR title[100], ok[100], label[100]; BOOL found; };

static BOOL CALLBACK find(HWND hwnd, LPARAM param)
{
    WCHAR name[40]; DWORD pid;
    GetClassNameW(hwnd, name, 40);
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd) || wcscmp(name, L"#32770")) return TRUE;
    *(HWND *)param = hwnd;
    return FALSE;
}

static DWORD WINAPI read_texts(void *arg)
{
    struct texts *texts = arg;
    HWND dialog = NULL;
    for (int i = 0; i < 100 && !dialog; i++) { Sleep(50); EnumWindows(find, (LPARAM)&dialog); }
    if (!dialog) return 1;
    Sleep(400);
    GetWindowTextW(dialog, texts->title, 100);
    GetDlgItemTextW(dialog, IDOK, texts->ok, 100);
    GetDlgItemTextW(dialog, 1090, texts->label, 100);
    texts->found = TRUE;
    PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
    return 0;
}

static struct texts show(int kind, int texts_set, const WCHAR *first, const WCHAR *text)
{
    struct texts texts = {0};
    IFileDialog *dialog;
    DWORD options;
    HANDLE thread;

    if (FAILED(CoCreateInstance(kind == 1 ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IFileDialog, (void **)&dialog))) return texts;
    if (first)
    {
        IFileDialog_SetTitle(dialog, first); IFileDialog_SetOkButtonLabel(dialog, first);
        IFileDialog_SetFileNameLabel(dialog, first);
    }
    if (texts_set)
    {
        IFileDialog_SetTitle(dialog, text); IFileDialog_SetOkButtonLabel(dialog, text);
        IFileDialog_SetFileNameLabel(dialog, text);
    }
    if (kind == 2) { IFileDialog_GetOptions(dialog, &options); IFileDialog_SetOptions(dialog, options | FOS_PICKFOLDERS); }
    thread = CreateThread(NULL, 0, read_texts, &texts, 0, NULL);
    IFileDialog_Show(dialog, NULL);
    WaitForSingleObject(thread, 10000);
    CloseHandle(thread);
    IFileDialog_Release(dialog);
    return texts;
}

static int check(const char *kind, const char *what, struct texts got, const WCHAR *title, const WCHAR *ok, const WCHAR *label)
{
    int bad = !got.found || wcscmp(got.title, title) || wcscmp(got.ok, ok) || wcscmp(got.label, label);
    printf("%s %s, %s: title \"%ls\", OK button \"%ls\", label \"%ls\"\n", bad ? "FAIL" : "ok  ", kind, what,
           got.title, got.ok, got.label);
    return bad;
}

int main(void)
{
    static const char *kinds[] = {"open", "save", "folder"};
    struct texts own[3];
    int failed = 0;

    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitialize(NULL);
    for (int kind = 0; kind < 3; kind++)
    {
        struct texts *t = &own[kind];
        *t = show(kind, 0, NULL, NULL);
        failed += check(kinds[kind], "nothing set", *t, *t->title ? t->title : L"(any)", *t->ok ? t->ok : L"(any)", t->label);
        failed += check(kinds[kind], "NULL", show(kind, 1, NULL, NULL), t->title, t->ok, t->label);
        failed += check(kinds[kind], "empty", show(kind, 1, NULL, L""), t->title, L"", t->label);
        failed += check(kinds[kind], "a text", show(kind, 1, NULL, L"Mine"), L"Mine", L"Mine", kind == 1 && !*t->label ? L"" : L"Mine");
        failed += check(kinds[kind], "a text, then empty", show(kind, 1, L"Mine", L""), t->title, L"", t->label);
    }
    if (!wcscmp(own[0].label, own[2].label) || !wcscmp(own[0].ok, own[2].ok) || !wcscmp(own[0].ok, own[1].ok))
    {
        printf("FAIL the folder and save dialogs have the texts of the open dialog\n");
        failed++;
    }
    printf("%d failed\n", failed);
    return failed;
}
