/*
 * test_netdfsenum.exe: NetDfsEnum answers with an error instead of ending the program.
 *
 * SOLIDWORKS calls it when it looks for the parts of an assembly and one was saved in a network folder, to find out
 * whether the server is there. It goes on after any error. Exit 0 if all is right. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o test_netdfsenum.exe test_netdfsenum.c -lnetapi32
 */
#include <stdio.h>
#include <windows.h>
#include <lm.h>
#include <lmdfs.h>

int main(void)
{
    static WCHAR server[] = L"\\\\swl-no-such-server";
    BYTE *buffer = NULL;
    DWORD count = 0, resume = 0;
    NET_API_STATUS status = NetDfsEnum(server, 300, MAX_PREFERRED_LENGTH, &buffer, &count, &resume);

    printf("NetDfsEnum returned %lu, %lu entries\n", (unsigned long)status, (unsigned long)count);
    if (buffer) NetApiBufferFree(buffer);
    return status == NERR_Success;
}
