/*
 * netlist.exe: the list of networks (INetworkListManager) is quick to get.
 *
 * SOLIDWORKS asks whether it is online for every window message once the mouse has been over the model, and
 * creates about five new list managers each time. Wine read all network adapters again for each of them,
 * which took 2.6 ms (issue 154). On Windows a service keeps the list ready.
 *
 * Prints the connectivity, the networks and the time for one list manager. Exit 0 if all of them give the
 * same answer and take less than a millisecond on average. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o netlist.exe netlist.c -lole32 -luuid
 */
#define COBJMACROS
#include <initguid.h>
#include <stdio.h>
#include <windows.h>
#include <netlistmgr.h>

static int query( NLM_CONNECTIVITY *connectivity, int *networks )
{
    INetworkListManager *manager;
    IEnumNetworks *list;
    INetwork *network;
    ULONG fetched;

    *networks = 0;
    if (FAILED(CoCreateInstance( &CLSID_NetworkListManager, NULL, CLSCTX_ALL, &IID_INetworkListManager, (void **)&manager )))
        return 0;
    INetworkListManager_GetConnectivity( manager, connectivity );
    if (SUCCEEDED(INetworkListManager_GetNetworks( manager, NLM_ENUM_NETWORK_ALL, &list )))
    {
        while (IEnumNetworks_Next( list, 1, &network, &fetched ) == S_OK && fetched)
        {
            ++*networks;
            INetwork_Release( network );
        }
        IEnumNetworks_Release( list );
    }
    INetworkListManager_Release( manager );
    return 1;
}

int main(void)
{
    NLM_CONNECTIVITY first = 0, connectivity = 0;
    int networks, count, i, failures = 0;
    ULONGLONG start;

    CoInitialize( NULL );
    if (!query( &first, &networks )) { printf( "FAILED: no list manager\n" ); return 1; }
    printf( "connectivity %#x, %d networks\n", first, networks );

    start = GetTickCount64();
    for (i = 0; i < 200; i++)
        if (!query( &connectivity, &count ) || connectivity != first || count != networks) failures++;
    start = GetTickCount64() - start;
    printf( "%.2f ms for one list manager, %d different answers\n", start / 200.0, failures );
    if (start >= 200) { printf( "FAILED: too slow\n" ); failures++; }
    CoUninitialize();
    return failures != 0;
}
