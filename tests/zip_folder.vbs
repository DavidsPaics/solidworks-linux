' ZIP archives and Folder.CopyHere through the shell objects. tests/zip_folder.py makes the files and checks the result.
' Usage: cscript //nologo zip_folder.vbs FOLDER
Option Explicit
Dim shell, fso, base, archive, i
Set shell = CreateObject("Shell.Application")
Set fso = CreateObject("Scripting.FileSystemObject")
base = fso.GetAbsolutePathName(WScript.Arguments(0))

Function Target(name)
    fso.CreateFolder base & "\" & name
    Set Target = shell.NameSpace(base & "\" & name)
End Function

WScript.Echo "not an archive: " & TypeName(shell.NameSpace(base & "\notazip.zip"))
WScript.Echo "missing file: " & TypeName(shell.NameSpace(base & "\missing.zip"))
Set archive = shell.NameSpace(base & "\test.zip")
WScript.Echo "items: " & archive.Items.Count
For i = 0 To archive.Items.Count - 1
    WScript.Echo archive.Items.Item(i).Name & " folder " & archive.Items.Item(i).IsFolder & " " & _
        Replace(archive.Items.Item(i).Path, base, "")
Next
WScript.Echo "missing item: " & TypeName(archive.ParseName("nothing.txt"))

' 20: no progress window, answer all questions with yes
Target("all").CopyHere archive.Items, 20
Target("folder").CopyHere archive.ParseName("folder"), 20
Target("path").CopyHere base & "\plain.txt", 20
Target("item").CopyHere shell.NameSpace(base).ParseName("plain.txt"), 20
On Error Resume Next
Target("bad").CopyHere shell.NameSpace(base & "\bad.zip").Items, 20
