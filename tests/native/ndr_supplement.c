/*
 * NdrStubCall3 and format type 0xb6, which newer MIDL compilers use: 0xb6, base type, offset of the actual
 * type, two attributes (for a string: its smallest and largest length). The 3DEXPERIENCE connector talks to
 * its session process this way.
 *
 * The test calls a procedure through local RPC. The format strings are those of
 *     int measure([in, string] const WCHAR *text, [in] int factor, [out] int *length);
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o ndr_supplement.exe ndr_supplement.c -lrpcrt4
 */
#include <windows.h>
#include <rpc.h>
#include <rpcndr.h>
#include <stdio.h>

#define SHORT_BYTES(x) (x) & 0xff, ((x) >> 8) & 0xff

static const RPC_SYNTAX_IDENTIFIER ndr_syntax =
    {{0x8a885d04, 0x1ceb, 0x11c9, {0x9f, 0xe8, 0x08, 0x00, 0x2b, 0x10, 0x48, 0x60}}, {2, 0}};
#define INTERFACE_ID {{0x7b3a1f52, 0x9c0e, 0x4c55, {0xa1, 0x11, 0x5e, 0x0c, 0x77, 0x21, 0x40, 0x21}}, {1, 0}}

static const unsigned char __attribute__((aligned(4))) types[] =
{
    SHORT_BYTES(0),
    0x25, 0x5c,                         /* 2: FC_C_WSTRING, FC_PAD */
    0xb6, 0x25, SHORT_BYTES(-4 & 0xffff), /* 4: supplement of the type at 6 - 4 = 2 */
    0, 0, 0, 0, 100, 0, 0, 0,           /*    length 0 to 100 */
    0
};

static const unsigned char __attribute__((aligned(4))) procs[] =
{
    0x32, 0x48, 0, 0, 0, 0,             /* FC_BIND_PRIMITIVE */
    SHORT_BYTES(0), SHORT_BYTES(0x20),  /* procedure 0, stack size */
    SHORT_BYTES(8), SHORT_BYTES(0x10),  /* buffers */
    0x46, 4, 0x0a, 1, 0, 0, 0, 0, 0, 0, 0, 0,
    SHORT_BYTES(0x10b), SHORT_BYTES(0), SHORT_BYTES(4),    /* text: type offset 4 */
    SHORT_BYTES(0x48), SHORT_BYTES(8), 0x08, 0,            /* factor */
    SHORT_BYTES(0x2150), SHORT_BYTES(0x10), 0x08, 0,       /* length */
    SHORT_BYTES(0x70), SHORT_BYTES(0x18), 0x08, 0,         /* return value */
    0
};
static const unsigned short proc_offsets[] = {0};

static handle_t binding;
static void * __RPC_USER allocate(size_t size) { return malloc(size); }
static void __RPC_USER release(void *ptr) { free(ptr); }

static LONG (WINAPI *stub_call)(void *, void *, PRPC_MESSAGE, DWORD *);

static int measure(const WCHAR *text, int factor, int *length)
{
    *length = lstrlenW(text);
    return *length * factor;
}

static void __RPC_STUB dispatch(PRPC_MESSAGE msg)
{
    DWORD phase = 0;
    stub_call(NULL, NULL, msg, &phase);
}

static const MIDL_STUB_DESC server_desc;
static const SERVER_ROUTINE routines[] = {(SERVER_ROUTINE)measure};
/* the first entry belongs to a syntax that is not in use, its strings must not be touched */
static MIDL_SYNTAX_INFO syntaxes[] =
{
    {.TransferSyntax = {{0x71710533, 0xbeba, 0x4937, {0x83, 0x19, 0xb5, 0xdb, 0xef, 0x9c, 0xcc, 0x36}}, {1, 0}}},
    {.ProcString = procs, .FmtStringOffset = proc_offsets, .TypeString = types},
};
static const MIDL_SERVER_INFO server_info =
    {&server_desc, routines, NULL, NULL, NULL, (PRPC_SYNTAX_IDENTIFIER)&ndr_syntax, 2, syntaxes};
static RPC_DISPATCH_FUNCTION functions[] = {dispatch, NULL};
static RPC_DISPATCH_TABLE table = {1, functions};
static RPC_SERVER_INTERFACE server = {sizeof(server), INTERFACE_ID, {}, &table, 0, NULL, NULL, &server_info, 0};
static RPC_CLIENT_INTERFACE client = {sizeof(client), INTERFACE_ID};

static const MIDL_STUB_DESC server_desc =
    {&server, allocate, release, {NULL}, NULL, NULL, NULL, NULL, types, 1, 0x50002, NULL, 0x50200ca, .mFlags = 1};
static const MIDL_STUB_DESC client_desc =
    {&client, allocate, release, {&binding}, NULL, NULL, NULL, NULL, types, 1, 0x50002, NULL, 0x50200ca, .mFlags = 1};

static int remote_measure(const WCHAR *text, int factor, int *length)
{
    return NdrClientCall2((PMIDL_STUB_DESC)&client_desc, procs, text, factor, length).Simple;
}

int main(void)
{
    static unsigned char protocol[] = "ncalrpc", endpoint[] = "swltest";
    unsigned char *string;
    int length = 0, ret;
    RPC_STATUS status;

    stub_call = (void *)GetProcAddress(GetModuleHandleA("rpcrt4.dll"), "NdrStubCall3");
    if (!stub_call)
    {
        printf("FAIL: rpcrt4 has no NdrStubCall3\n");
        return 1;
    }
    server.TransferSyntax = client.TransferSyntax = syntaxes[1].TransferSyntax = ndr_syntax;

    status = RpcServerUseProtseqEpA(protocol, 20, endpoint, NULL);
    if (!status) status = RpcServerRegisterIf(&server, NULL, NULL);
    if (!status) status = RpcServerListen(1, 20, TRUE);
    if (!status) status = RpcStringBindingComposeA(NULL, protocol, NULL, endpoint, NULL, &string);
    if (!status) status = RpcBindingFromStringBindingA(string, &binding);
    if (status)
    {
        printf("FAIL: RPC server: error %ld\n", status);
        return 1;
    }
    ret = remote_measure(L"connector", 3, &length);
    printf("%s: result %d, length %d\n", ret == 27 && length == 9 ? "ok" : "FAIL", ret, length);
    return ret != 27 || length != 9;
}
