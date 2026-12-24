/*
 * [!file] in the command of a deferred custom action is the short path of the file, but only if the file
 * was there before the installation: Windows Installer fills in the command before it copies the files.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o msi_file_path.exe msi_file_path.c -lmsi
 */
#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include <stdio.h>

#define SOURCE "C:\\swl-msi"
#define FOLDER "C:\\Program Files\\A long folder name"
#define TARGET FOLDER "\\A long file name.txt"
#define OUTPUT SOURCE "\\output.txt"

static const char *const queries[] =
{
    "CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    "INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{7B3A1F52-9C0E-4C55-A111-5E0C77214031}')",
    "INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'swl test')",
    "INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    "INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    "INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'swl')",
    "CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL PRIMARY KEY `Directory`)",
    "INSERT INTO `Directory` (`Directory`, `DefaultDir`) VALUES ('TARGETDIR', 'SourceDir')",
    "INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('ProgramFiles64Folder', 'TARGETDIR', '.')",
    "INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('FOLDER', 'ProgramFiles64Folder', 'ALONGF~1|A long folder name:.')",
    "CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    "INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `KeyPath`) VALUES ('comp', '{7B3A1F52-9C0E-4C55-A111-5E0C77214032}', 'FOLDER', 256, 'file')",
    "CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    "INSERT INTO `Feature` (`Feature`, `Display`, `Level`, `Attributes`) VALUES ('feature', 1, 1, 0)",
    "CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    "INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('feature', 'comp')",
    "CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` SHORT NOT NULL PRIMARY KEY `File`)",
    "INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Attributes`, `Sequence`) VALUES ('file', 'comp', 'ALONGF~1.TXT|A long file name.txt', 3, 8192, 1)",
    "CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` SHORT NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    "INSERT INTO `Media` (`DiskId`, `LastSequence`) VALUES (1, 1)",
    "CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), `Target` CHAR(255) PRIMARY KEY `Action`)",
    "INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES ('show', 3106, 'TARGETDIR', 'C:\\windows\\system32\\cmd.exe /c echo [!file]>" OUTPUT "')",
    "CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 800)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 900)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 1000)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 1400)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 1500)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 1600)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFiles', 3500)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFiles', 4000)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('show', 'NOT REMOVE', 4100)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 6100)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 6300)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 6400)",
    "INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 6600)",
};

static int failures;

static BOOL create_package(const char *path)
{
    MSIHANDLE db, view, info;
    UINT err;
    int i;

    if (MsiOpenDatabaseA(path, MSIDBOPEN_CREATE, &db)) return FALSE;
    for (i = 0; i < ARRAYSIZE(queries); i++)
    {
        if (!(err = MsiDatabaseOpenViewA(db, queries[i], &view)))
        {
            err = MsiViewExecute(view, 0);
            MsiCloseHandle(view);
        }
        if (err)
        {
            printf("FAIL: error %u in %s\n", err, queries[i]);
            return FALSE;
        }
    }
    MsiGetSummaryInformationA(db, NULL, 10, &info);
    MsiSummaryInfoSetPropertyA(info, 7, VT_LPSTR, 0, NULL, "x64;1033");
    MsiSummaryInfoSetPropertyA(info, 9, VT_LPSTR, 0, NULL, "{7B3A1F52-9C0E-4C55-A111-5E0C77214033}");
    MsiSummaryInfoSetPropertyA(info, 14, VT_I4, 200, NULL, NULL);
    MsiSummaryInfoSetPropertyA(info, 15, VT_I4, 0, NULL, NULL);
    MsiSummaryInfoPersist(info);
    MsiCloseHandle(info);
    err = MsiDatabaseCommit(db);
    MsiCloseHandle(db);
    return !err;
}

static void write_file(const char *path)
{
    FILE *file = fopen(path, "wb");

    fputs("old", file);
    fclose(file);
}

static void test(const char *what, BOOL is_short)
{
    char path[MAX_PATH] = "";
    UINT err = MsiInstallProductA(SOURCE "\\test.msi", "");
    FILE *file = fopen(OUTPUT, "r");
    BOOL ok;

    if (file)
    {
        fgets(path, sizeof(path), file);
        path[strcspn(path, "\r\n")] = 0;
        fclose(file);
    }
    ok = !err && (is_short ? strchr(path, '~') && GetFileAttributesA(path) == GetFileAttributesA(TARGET) : !strcmp(path, TARGET));
    printf("%s: %s: error %u, path %s\n", ok ? "ok" : "FAIL", what, err, path);
    if (!ok) failures++;
    MsiInstallProductA(SOURCE "\\test.msi", "REMOVE=ALL");
    DeleteFileA(OUTPUT);
}

int main(void)
{
    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    CreateDirectoryA(SOURCE, NULL);
    write_file(SOURCE "\\A long file name.txt");
    if (!create_package(SOURCE "\\test.msi")) return 1;

    test("new file", FALSE);
    CreateDirectoryA(FOLDER, NULL);
    write_file(TARGET);
    test("file that was there before", TRUE);

    DeleteFileA(TARGET);
    RemoveDirectoryA(FOLDER);
    DeleteFileA(SOURCE "\\A long file name.txt");
    DeleteFileA(SOURCE "\\test.msi");
    RemoveDirectoryA(SOURCE);
    return failures != 0;
}
