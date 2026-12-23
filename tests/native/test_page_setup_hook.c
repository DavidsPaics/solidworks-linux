/*
 * Checks that the page setup dialog is filled in when a program's hook gets WM_INITDIALOG.
 *
 * SOLIDWORKS reads the paper sizes there. Wine called the hook first and filled in the dialog afterwards, so
 * File > Print > Page Setup said "Invalid parameter." and had no paper sizes.
 * The dialog closes by itself and nothing is printed.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o pagesetup.exe test_page_setup_hook.c -lcomdlg32 -lwinspool
 * Run:   wine pagesetup.exe
 * Exit code: 0 = passed, 1 = failed, 77 = skipped because there is no printer.
 */
#include <windows.h>
#include <commdlg.h>
#include <dlgs.h>
#include <winspool.h>
#include <stdio.h>

static int calls, papers = -1, selected = -1, sources = -1, orientation = -1;
static LPARAM init_param;

static UINT_PTR CALLBACK hook( HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam )
{
    (void)wparam;
    if (msg == WM_INITDIALOG)
    {
        calls++;
        init_param = lparam;
        papers = SendDlgItemMessageW( dlg, cmb2, CB_GETCOUNT, 0, 0 );
        selected = SendDlgItemMessageW( dlg, cmb2, CB_GETCURSEL, 0, 0 );
        sources = SendDlgItemMessageW( dlg, cmb3, CB_GETCOUNT, 0, 0 );
        orientation = IsDlgButtonChecked( dlg, rad1 ) + IsDlgButtonChecked( dlg, rad2 );
        PostMessageW( dlg, WM_COMMAND, IDCANCEL, 0 );
        return TRUE;
    }
    return FALSE;
}

int main( void )
{
    PAGESETUPDLGW setup = { .lStructSize = sizeof(setup) };
    DWORD size = 0;
    BOOL ok;

    GetDefaultPrinterW( NULL, &size );
    if (!size)
    {
        printf( "skipped: no printer\n" );
        return 77;
    }
    setup.Flags = PSD_ENABLEPAGESETUPHOOK;
    setup.lpfnPageSetupHook = hook;
    PageSetupDlgW( &setup );
    printf( "hook calls %d, paper sizes %d (selected %d), sources %d, orientation buttons set %d\n",
            calls, papers, selected, sources, orientation );
    ok = calls == 1 && init_param == (LPARAM)&setup && papers > 0 && selected >= 0 && sources > 0 && orientation == 1;
    printf( "%s\n", ok ? "PASS" : "FAIL" );
    return !ok;
}
