/* Compare only the known identities supplied by the private UDisks fixture. */
#include <windows.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <stdio.h>
#include <string.h>

static const char *check_disk(const WCHAR *name)
{
    STORAGE_PROPERTY_QUERY query = {0};
    union
    {
        STORAGE_DEVICE_DESCRIPTOR descriptor;
        BYTE bytes[2048];
    } response;
    DWORD size, offset;
    const char *serial;
    HANDLE disk = CreateFileW(name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);

    if (disk == INVALID_HANDLE_VALUE) return "open failed";
    query.PropertyId = StorageDeviceProperty;
    query.QueryType = PropertyStandardQuery;
    if (!DeviceIoControl(disk, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query),
                         &response, sizeof(response), &size, NULL))
    {
        CloseHandle(disk);
        return "identity query failed";
    }
    CloseHandle(disk);
    if (size < sizeof(response.descriptor)) return "short storage descriptor";

    offset = response.descriptor.SerialNumberOffset;
    if (!offset) return "none";
    if (offset >= size || !memchr(response.bytes + offset, 0, size - offset)) return "invalid descriptor";
    serial = (const char *)response.bytes + offset;
    if (!strcmp(serial, "swl-test-system-disk")) return "system";
    if (!strcmp(serial, "swl-test-other-disk")) return "other";
    return "unexpected identity";
}

int main(int argc, char **argv)
{
    const char *drive, *disk;

    if (argc != 2) return 1;
    drive = check_disk(L"\\\\.\\C:");
    disk = check_disk(L"\\\\.\\PhysicalDrive0");
    printf("C: %s\nPhysicalDrive0: %s\n", drive, disk);
    return strcmp(drive, argv[1]) || strcmp(disk, argv[1]);
}
