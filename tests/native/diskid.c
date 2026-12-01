/* diskid.exe - print what a Windows program sees when it identifies the system disk,
 * the way licensing code (FlexNet) does: storage property, SCSI address, SMART, geometry.
 * Build: x86_64-w64-mingw32-gcc -O2 -o diskid.exe diskid.c   (i686-w64-mingw32-gcc for 32-bit) */
#include <windows.h>
#include <winioctl.h>
#include <ntddscsi.h>
#include <stdio.h>

static void query(const char *path)
{
    HANDLE h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    BYTE buf[4096];
    DWORD ret;
    printf("== %s: handle %s (err %lu)\n", path, h == INVALID_HANDLE_VALUE ? "FAILED" : "ok", GetLastError());
    if (h == INVALID_HANDLE_VALUE) return;

    STORAGE_PROPERTY_QUERY q = { StorageDeviceProperty, PropertyStandardQuery };
    memset(buf, 0, sizeof(buf));
    if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), buf, sizeof(buf), &ret, NULL))
    {
        STORAGE_DEVICE_DESCRIPTOR *d = (void *)buf;
        printf("  storage property: bus %d vendor '%s' product '%s' serial '%s'\n", d->BusType,
               d->VendorIdOffset ? (char *)buf + d->VendorIdOffset : "",
               d->ProductIdOffset ? (char *)buf + d->ProductIdOffset : "",
               d->SerialNumberOffset ? (char *)buf + d->SerialNumberOffset : "");
    }
    else printf("  storage property: error %lu\n", GetLastError());

    SCSI_ADDRESS a;
    if (DeviceIoControl(h, IOCTL_SCSI_GET_ADDRESS, NULL, 0, &a, sizeof(a), &ret, NULL))
        printf("  scsi address: port %u path %u target %u lun %u\n", a.PortNumber, a.PathId, a.TargetId, a.Lun);
    else printf("  scsi address: error %lu\n", GetLastError());

    GETVERSIONINPARAMS v;
    if (DeviceIoControl(h, SMART_GET_VERSION, NULL, 0, &v, sizeof(v), &ret, NULL))
        printf("  smart version: %u.%u caps %lx\n", v.bVersion, v.bRevision, v.fCapabilities);
    else printf("  smart version: error %lu\n", GetLastError());

    DISK_GEOMETRY g;
    if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &g, sizeof(g), &ret, NULL))
        printf("  geometry: cyl %lld media %d bytes/sector %lu\n", g.Cylinders.QuadPart, g.MediaType, g.BytesPerSector);
    else printf("  geometry: error %lu\n", GetLastError());
    CloseHandle(h);
}

int main(void)
{
    char vol[MAX_PATH]; DWORD serial = 0;
    if (GetVolumeInformationA("C:\\", vol, sizeof(vol), &serial, NULL, NULL, NULL, 0))
        printf("C: volume serial %08lx label '%s'\n", serial, vol);
    query("\\\\.\\PhysicalDrive0");
    query("\\\\.\\C:");
    return 0;
}
