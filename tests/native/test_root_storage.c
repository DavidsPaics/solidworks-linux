/* Test IRootStorage, which tells the outermost storage of a file from the parts inside it.
 *
 * The macro editor looks for it to find the file a macro belongs to. Without it, closing the editor asks
 * "Save changes to apc?", after the part inside the file, instead of naming the file.
 *
 * Its only method, SwitchToFile, copies the file to a new one and goes on working there: changes that aren't
 * committed yet end up in the new file only, and open streams and inner storages stay usable.
 *
 * Works in a folder of its own below %TEMP%. Exit code 0 when everything is as on Windows. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <objbase.h>
#include <stdio.h>

#define EXCLUSIVE (STGM_READWRITE | STGM_SHARE_EXCLUSIVE)

static WCHAR first[MAX_PATH], second[MAX_PATH], copy[MAX_PATH];
static int failures;

static void check( BOOL ok, const char *what )
{
    printf( "%s: %s\n", ok ? "ok" : "FAIL", what );
    if (!ok) failures++;
}

static void check_hr( HRESULT hr, HRESULT expect, const char *what )
{
    printf( "%s: %s (%08lx)\n", hr == expect ? "ok" : "FAIL", what, (unsigned long)hr );
    if (hr != expect) failures++;
}

static void put( IStorage *stg, const WCHAR *name, const char *text )
{
    IStream *stream;

    if (IStorage_CreateStream( stg, name, STGM_CREATE | EXCLUSIVE, 0, 0, &stream )) return;
    IStream_Write( stream, text, strlen( text ), NULL );
    IStream_Release( stream );
}

static const char *get( IStorage *stg, const WCHAR *name )
{
    static char text[40];
    IStream *stream;
    ULONG size = 0;

    if (IStorage_OpenStream( stg, name, NULL, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &stream )) return "none";
    IStream_Read( stream, text, sizeof(text) - 1, &size );
    IStream_Release( stream );
    text[size] = 0;
    return text;
}

/* a file with the stream "one" and the storage "sub", which holds the stream "inner" */
static void make( const WCHAR *name )
{
    IStorage *stg, *sub;

    if (StgCreateDocfile( name, STGM_CREATE | EXCLUSIVE, 0, &stg )) return;
    put( stg, L"one", "old" );
    IStorage_CreateStorage( stg, L"sub", EXCLUSIVE, 0, 0, &sub );
    put( sub, L"inner", "old" );
    IStorage_Release( sub );
    IStorage_Release( stg );
}

/* streams one, two, three and sub\inner of a file; reads a copy, so the file may be in use */
static const char *content( const WCHAR *name )
{
    static const WCHAR *streams[] = { L"one", L"two", L"three" };
    static char text[200];
    IStorage *stg, *sub;
    int i;

    if (!CopyFileW( name, copy, FALSE )) return "no file";
    text[0] = 0;
    if (StgOpenStorage( copy, NULL, STGM_READ | STGM_SHARE_DENY_WRITE, NULL, 0, &stg )) return "no storage";
    for (i = 0; i < 3; i++) sprintf( text + strlen( text ), "%s ", get( stg, streams[i] ) );
    if (!IStorage_OpenStorage( stg, L"sub", NULL, STGM_READ | STGM_SHARE_EXCLUSIVE, NULL, 0, &sub ))
    {
        strcat( text, get( sub, L"inner" ) );
        IStorage_Release( sub );
    }
    IStorage_Release( stg );
    DeleteFileW( copy );
    return text;
}

static void check_content( const WCHAR *name, const char *expect, const char *what )
{
    const char *found = content( name );

    printf( "%s: %s (%s)\n", !strcmp( found, expect ) ? "ok" : "FAIL", what, found );
    if (strcmp( found, expect )) failures++;
}

static BOOL has_name( IStorage *stg, const WCHAR *expect )
{
    STATSTG stat;
    BOOL ret;

    memset( &stat, 0, sizeof(stat) );
    if (IStorage_Stat( stg, &stat, STATFLAG_DEFAULT ) || !stat.pwcsName) return FALSE;
    ret = !lstrcmpiW( stat.pwcsName, expect );
    if (!ret) printf( "  name is %ls\n", stat.pwcsName );
    CoTaskMemFree( stat.pwcsName );
    return ret;
}

static BOOL is_free( const WCHAR *name )
{
    HANDLE file = CreateFileW( name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, 0 );

    if (file == INVALID_HANDLE_VALUE) return FALSE;
    CloseHandle( file );
    return TRUE;
}

static IRootStorage *get_root( IStorage *stg )
{
    IRootStorage *root = NULL;

    IStorage_QueryInterface( stg, &IID_IRootStorage, (void **)&root );
    return root;
}

static HRESULT switch_to( IStorage *stg, const WCHAR *name )
{
    IRootStorage *root = get_root( stg );
    HRESULT hr;

    if (!root) return E_NOINTERFACE;
    hr = IRootStorage_SwitchToFile( root, (WCHAR *)name );
    IRootStorage_Release( root );
    return hr;
}

static void test_interface(void)
{
    IStorage *stg, *sub, *same = NULL;
    IRootStorage *root;

    make( first );
    if (StgOpenStorage( first, NULL, STGM_TRANSACTED | STGM_READWRITE | STGM_SHARE_DENY_WRITE, NULL, 0, &stg )) return;
    root = get_root( stg );
    check( root != NULL, "the storage of a file has IRootStorage" );
    if (root)
    {
        IRootStorage_QueryInterface( root, &IID_IStorage, (void **)&same );
        check( same == stg, "  and it belongs to the same object" );
        if (same) IStorage_Release( same );
        IRootStorage_Release( root );
    }
    IStorage_OpenStorage( stg, L"sub", NULL, STGM_TRANSACTED | EXCLUSIVE, NULL, 0, &sub );
    root = get_root( sub );
    check( !root, "a storage inside it doesn't" );
    if (root) IRootStorage_Release( root );
    IStorage_Release( sub );
    check( IStorage_Release( stg ) == 0, "no reference is left" );

    if (StgCreateDocfile( second, STGM_SIMPLE | STGM_CREATE | EXCLUSIVE, 0, &stg )) return;
    root = get_root( stg );
    check( !root, "a storage in simple mode doesn't either" );
    if (root) IRootStorage_Release( root );
    IStorage_Release( stg );
    DeleteFileW( second );
}

static void test_switch( const char *mode_name, DWORD mode )
{
    const BOOL transacted = (mode & STGM_TRANSACTED) != 0;
    IStorage *stg, *sub;
    IStream *stream;
    char text[4] = "";

    printf( "%s:\n", mode_name );
    make( first );
    DeleteFileW( second );
    if (StgOpenStorage( first, NULL, mode, NULL, 0, &stg )) { check( FALSE, "open" ); return; }
    put( stg, L"two", "before" );
    IStorage_OpenStorage( stg, L"sub", NULL, (mode & STGM_TRANSACTED) | EXCLUSIVE, NULL, 0, &sub );
    IStorage_OpenStream( stg, L"one", NULL, EXCLUSIVE, 0, &stream );

    check_hr( switch_to( stg, second ), S_OK, "switch to a new file" );
    check( has_name( stg, second ), "the storage has the new name" );
    check( is_free( first ), "the old file is free" );
    check( !is_free( second ), "the new file is in use" );
    check_content( second, transacted ? "old none none old" : "old before none old", "the new file is a copy" );

    IStream_Read( stream, text, 3, NULL );
    check( !strcmp( text, "old" ), "a stream that was open can be read" );
    check_hr( IStream_Write( stream, "er", 2, NULL ), S_OK, "  and written" );
    IStream_Release( stream );
    put( sub, L"inner", "new" );
    check_hr( IStorage_Commit( sub, 0 ), S_OK, "commit a storage inside" );
    IStorage_Release( sub );
    put( stg, L"three", "after" );
    check_hr( IStorage_Commit( stg, 0 ), S_OK, "commit" );
    check( IStorage_Release( stg ) == 0, "no reference is left" );

    check_content( first, transacted ? "old none none old" : "old before none old", "the old file has no later changes" );
    check_content( second, "older before after new", "the new file has them all" );
    check( is_free( second ), "the new file is free" );
}

static void test_errors(void)
{
    WCHAR missing[MAX_PATH];
    ILockBytes *bytes;
    IStorage *stg;

    printf( "errors:\n" );
    lstrcpyW( missing, second );
    lstrcatW( missing, L"none\\file.stg" );
    make( first );
    make( second );
    if (StgOpenStorage( first, NULL, STGM_TRANSACTED | EXCLUSIVE, NULL, 0, &stg )) return;
    put( stg, L"two", "before" );
    check_hr( switch_to( stg, second ), STG_E_FILEALREADYEXISTS, "a file that exists" );
    check_hr( switch_to( stg, first ), STG_E_FILEALREADYEXISTS, "the same file" );
    check_hr( switch_to( stg, missing ), STG_E_PATHNOTFOUND, "a missing folder" );
    check_hr( switch_to( stg, NULL ), STG_E_INVALIDNAME, "no name" );
    check( has_name( stg, first ), "the storage keeps its file" );
    check_hr( IStorage_Commit( stg, 0 ), S_OK, "  and still works" );
    IStorage_Release( stg );
    check_content( first, "old before none old", "  with its changes" );
    check_content( second, "old none none old", "the file that existed is unchanged" );
    DeleteFileW( second );

    if (!StgOpenStorage( first, NULL, STGM_READ | STGM_SHARE_DENY_WRITE, NULL, 0, &stg ))
    {
        check_hr( switch_to( stg, second ), STG_E_ACCESSDENIED, "opened for reading only" );
        IStorage_Release( stg );
    }
    CreateILockBytesOnHGlobal( NULL, TRUE, &bytes );
    if (!StgCreateDocfileOnILockBytes( bytes, STGM_CREATE | EXCLUSIVE, 0, &stg ))
    {
        check_hr( switch_to( stg, second ), STG_E_NOTFILEBASEDSTORAGE, "a storage in memory" );
        IStorage_Release( stg );
    }
    ILockBytes_Release( bytes );
    check( GetFileAttributesW( second ) == INVALID_FILE_ATTRIBUTES, "no file is left behind" );
}

static void test_temporary(void)
{
    WCHAR name[MAX_PATH] = L"";
    STATSTG stat;
    IStorage *stg;

    printf( "temporary file:\n" );
    if (StgCreateDocfile( NULL, STGM_DELETEONRELEASE | EXCLUSIVE, 0, &stg )) return;
    put( stg, L"one", "new" );
    if (!IStorage_Stat( stg, &stat, STATFLAG_DEFAULT ) && stat.pwcsName)
    {
        lstrcpynW( name, stat.pwcsName, MAX_PATH );
        CoTaskMemFree( stat.pwcsName );
    }
    check( GetFileAttributesW( name ) != INVALID_FILE_ATTRIBUTES, "it exists" );
    check_hr( switch_to( stg, L"second.stg" ), S_OK, "switch to a name without a folder" );
    check( has_name( stg, second ), "the storage has the full name" );
    printf( "info: the temporary file %s\n", GetFileAttributesW( name ) == INVALID_FILE_ATTRIBUTES ? "is gone" : "still exists" );
    IStorage_Release( stg );
    printf( "info: after the release the temporary file %s, the new file %s\n",
            GetFileAttributesW( name ) == INVALID_FILE_ATTRIBUTES ? "is gone" : "still exists",
            GetFileAttributesW( second ) == INVALID_FILE_ATTRIBUTES ? "is gone" : "exists" );
    if (name[0]) DeleteFileW( name ); /* Windows keeps it */
    DeleteFileW( second );
}

int main(void)
{
    WCHAR dir[MAX_PATH], back[MAX_PATH];

    CoInitialize( NULL );
    GetCurrentDirectoryW( MAX_PATH, back );
    GetTempPathW( MAX_PATH, dir );
    wsprintfW( dir + lstrlenW( dir ), L"rootstorage%u", GetCurrentProcessId() );
    if (!CreateDirectoryW( dir, NULL ) || !SetCurrentDirectoryW( dir ))
    {
        printf( "FAIL: can't create a folder\n" );
        return 1;
    }
    wsprintfW( first, L"%s\\first.stg", dir );
    wsprintfW( second, L"%s\\second.stg", dir );
    wsprintfW( copy, L"%s\\copy.stg", dir );

    test_interface();
    test_switch( "transacted, exclusive", STGM_TRANSACTED | EXCLUSIVE );
    test_switch( "transacted, shared", STGM_TRANSACTED | STGM_READWRITE | STGM_SHARE_DENY_NONE );
    test_switch( "direct", EXCLUSIVE );
    test_errors();
    test_temporary();

    DeleteFileW( first );
    DeleteFileW( second );
    SetCurrentDirectoryW( back );
    check( RemoveDirectoryW( dir ), "all files are closed and deleted" );
    CoUninitialize();
    printf( failures ? "%d failures\n" : "all as on Windows\n", failures );
    return failures != 0;
}
