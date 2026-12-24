/*
 * RegSetValueExW adds a terminating null to a string if the caller forgot it. The size decides: with an
 * odd number of bytes, Windows 11 stores exactly what it gets.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o regsetvalue_size.exe regsetvalue_size.c
 */
#include <windows.h>
#include <stdio.h>

int main(void)
{
    static const WCHAR data[8] = L"abcd";
    int failures = 0;
    DWORD size;
    HKEY key;

    RegCreateKeyA(HKEY_CURRENT_USER, "Software\\swl-test", &key);
    for (size = 1; size <= 11; size++)
    {
        /* only 8 bytes are a string whose terminating null follows in the buffer */
        DWORD expected = size == 8 ? 10 : size, stored = 0;
        LSTATUS err = RegSetValueExW(key, L"value", 0, REG_SZ, (const BYTE *)data, size);

        RegQueryValueExW(key, L"value", NULL, NULL, NULL, &stored);
        printf("%s: %lu bytes: error %ld, %lu stored\n", !err && stored == expected ? "ok" : "FAIL", size, err, stored);
        if (err || stored != expected) failures++;
    }
    RegCloseKey(key);
    RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\swl-test");
    return failures != 0;
}
