/* Test that EnumPrinters doesn't offer paper printers to programs that ask for 3D printers only.
 *
 * The page Print3D of SOLIDWORKS asks with PRINTER_ENUM_CATEGORY_3D. With the ordinary printers in the answer it
 * chose the first of them, with a print volume of 0 x 0 x 0, and OK would have sent it a print job.
 *
 * Adds a printer named "swl-test-printer" to the registry of the prefix and removes it again, so this only works
 * with Wine. Exit code 0 when everything is as expected. */
#include <windows.h>
#include <winspool.h>
#include <stdio.h>

#ifndef PRINTER_ENUM_CATEGORY_3D
#define PRINTER_ENUM_CATEGORY_ALL 0x02000000
#define PRINTER_ENUM_CATEGORY_3D 0x04000000
#endif

static const char key_name[] = "System\\CurrentControlSet\\Control\\Print\\Printers\\swl-test-printer";
static int failures;

static void check( BOOL ok, const char *what )
{
    printf( "%s: %s\n", ok ? "ok" : "FAIL", what );
    if (!ok) failures++;
}

/* number of printers, -1 on failure; found: whether ours is among them */
static int list( DWORD flags, BOOL *found )
{
    static BYTE buffer[65536];
    PRINTER_INFO_4A *info = (PRINTER_INFO_4A *)buffer;
    DWORD needed, count = 0, i;

    *found = FALSE;
    if (!EnumPrintersA( flags, NULL, 4, buffer, sizeof(buffer), &needed, &count )) return -1;
    for (i = 0; i < count; i++) if (!strcmp( info[i].pPrinterName, "swl-test-printer" )) *found = TRUE;
    return count;
}

int main(void)
{
    static const struct { const char *name, *value; } values[] =
    {
        { "Name", "swl-test-printer" }, { "Printer Driver", "swl-test" }, { "Port", "FILE:" }, { "Datatype", "RAW" },
    };
    DWORD attributes = PRINTER_ATTRIBUTE_LOCAL, needed, count;
    BOOL found;
    HKEY key;
    int i, n;

    if (RegCreateKeyExA( HKEY_LOCAL_MACHINE, key_name, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &key, NULL ))
    {
        printf( "FAIL: can't add the test printer\n" );
        return 1;
    }
    for (i = 0; i < ARRAYSIZE(values); i++)
        RegSetValueExA( key, values[i].name, 0, REG_SZ, (const BYTE *)values[i].value, strlen( values[i].value ) + 1 );
    RegSetValueExA( key, "Attributes", 0, REG_DWORD, (const BYTE *)&attributes, sizeof(attributes) );
    RegCloseKey( key );

    n = list( PRINTER_ENUM_LOCAL, &found );
    check( n > 0 && found, "the printer is in the list of local printers" );
    n = list( PRINTER_ENUM_LOCAL | PRINTER_ENUM_CATEGORY_ALL, &found );
    check( n > 0 && found, "and in the list of all kinds of printers" );
    n = list( PRINTER_ENUM_LOCAL | PRINTER_ENUM_CATEGORY_3D, &found );
    check( !n && !found, "but not in the list of 3D printers, which is empty" );
    needed = count = 0xdead;
    check( EnumPrintersA( PRINTER_ENUM_LOCAL | PRINTER_ENUM_CATEGORY_3D, NULL, 2, NULL, 0, &needed, &count )
           && !needed && !count, "asking for the size of the 3D list succeeds with 0" );

    RegDeleteKeyA( HKEY_LOCAL_MACHINE, key_name );
    printf( "%d failures\n", failures );
    return failures != 0;
}
