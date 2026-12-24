/*
 * A service has full administrator rights, also without a manifest that asks for them.
 * The 3DEXPERIENCE Launcher installs the SOLIDWORKS connector from its service.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o service_admin.exe service_admin.c
 */
#include <windows.h>
#include <stdio.h>

#define NAME "swltest"
#define KEY  "Software\\swl-test-service"

static void WINAPI control(DWORD code)
{
}

static void WINAPI service_main(DWORD argc, char **argv)
{
    SERVICE_STATUS status = {SERVICE_WIN32_OWN_PROCESS, SERVICE_STOPPED};

    SetServiceStatus(RegisterServiceCtrlHandlerA(NAME, control), &status);
}

static DWORD get_elevation(void)
{
    DWORD elevated = 0, size;
    HANDLE token;

    OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token);
    GetTokenInformation(token, TokenElevation, &elevated, sizeof(elevated), &size);
    CloseHandle(token);
    return elevated;
}

int main(int argc, char **argv)
{
    SERVICE_TABLE_ENTRYA table[] = {{(char *)NAME, service_main}, {0}};
    char path[MAX_PATH], command[MAX_PATH + 10];
    DWORD elevated = 99, size = sizeof(elevated);
    SC_HANDLE manager, service;
    int i;

    if (argc > 1)  /* started as the service */
    {
        elevated = get_elevation();
        RegSetKeyValueA(HKEY_LOCAL_MACHINE, KEY, "elevated", REG_DWORD, &elevated, sizeof(elevated));
        return !StartServiceCtrlDispatcherA(table);
    }

    GetModuleFileNameA(NULL, path, sizeof(path));
    snprintf(command, sizeof(command), "\"%s\" service", path);
    manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    service = CreateServiceA(manager, NAME, NAME, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START,
                             SERVICE_ERROR_NORMAL, command, NULL, NULL, NULL, NULL, NULL);
    if (!service)
    {
        printf("FAIL: CreateService: error %lu\n", GetLastError());
        return 1;
    }
    StartServiceA(service, 0, NULL);
    for (i = 0; i < 50; i++)
    {
        if (!RegGetValueA(HKEY_LOCAL_MACHINE, KEY, "elevated", RRF_RT_REG_DWORD, NULL, &elevated, &size)) break;
        Sleep(100);
    }
    DeleteService(service);
    RegDeleteKeyA(HKEY_LOCAL_MACHINE, KEY);
    printf("%s: service elevated: %lu (this program: %lu)\n", elevated == 1 ? "ok" : "FAIL", elevated, get_elevation());
    return elevated != 1;
}
