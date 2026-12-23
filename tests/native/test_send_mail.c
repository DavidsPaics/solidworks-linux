/*
 * Sends two files by mail and deletes them at once, for tests/run-mail-smoke.sh.
 *
 * File > Send To in SOLIDWORKS writes the document to a temporary file, passes it to MAPISendMail with the name that
 * the attachment should have, and deletes the file when the function returns.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o send-mail.exe test_send_mail.c
 */
#include <windows.h>
#include <mapi.h>
#include <stdio.h>

static char *create_file( char *path, const char *content )
{
    char temp[MAX_PATH];
    DWORD written;
    HANDLE file;

    GetTempPathA( MAX_PATH, temp );
    GetTempFileNameA( temp, "SW", 0, path );
    file = CreateFileA( path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL );
    WriteFile( file, content, strlen( content ), &written, NULL );
    CloseHandle( file );
    SetFileAttributesA( path, FILE_ATTRIBUTE_READONLY );
    return path;
}

int main(void)
{
    static char name[] = "part with spaces.SLDPRT", subject[] = "Two files";
    char path[2][MAX_PATH];
    MapiFileDesc files[2] = {{ 0 }};
    MapiMessage message = { 0 };
    LPMAPISENDMAIL send_mail;
    ULONG ret;
    int i;

    if (!(send_mail = (LPMAPISENDMAIL)(void *)GetProcAddress( LoadLibraryA( "mapi32.dll" ), "MAPISendMail" ))) return 1;
    for (i = 0; i < 2; i++)
    {
        files[i].nPosition = -1;
        files[i].lpszPathName = create_file( path[i], i ? "second" : "first" );
        files[i].lpszFileName = name;
    }
    message.lpszSubject = subject;
    message.nFileCount = 2;
    message.lpFiles = files;

    ret = send_mail( 0, 0, &message, MAPI_DIALOG, 0 );
    for (i = 0; i < 2; i++)
    {
        SetFileAttributesA( path[i], FILE_ATTRIBUTE_NORMAL );
        DeleteFileA( path[i] );
    }
    if (ret) printf( "MAPISendMail returned %lu\n", ret );
    return ret != SUCCESS_SUCCESS;
}
