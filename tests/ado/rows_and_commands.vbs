' ADO on an SQLite file, the way SOLIDWORKS CAM uses it: read, add, change, delete and find rows, and run
' commands with parameters. Prints one line per check and returns the number of failures.
'
' Needs the ODBC driver that SOLIDWORKS CAM installs. Use a COPY of the database: the test creates and
' drops a table in it.
'   cp "$WINEPREFIX/drive_c/ProgramData/SOLIDWORKS/SOLIDWORKS CAM 2026/TechDB/TechDB.cwdb" /tmp/copy.cwdb
'   bin/sw-wine wine cscript //nologo 'Z:\path\to\rows_and_commands.vbs' 'Z:\tmp\copy.cwdb'
Option Explicit
On Error Resume Next
Dim cn, rs, cmd, i, n, location, lock, failures, where, umlaut
umlaut = ChrW(228) & ChrW(257)

Sub Check(what, value, expected)
  Dim text
  text = where & what & ": " & value
  If Err.Number <> 0 Then text = text & " error " & Hex(Err.Number) & " " & Err.Description
  If Err.Number <> 0 Or CStr(value) <> CStr(expected) Then
    failures = failures + 1
    WScript.Echo "FAILED " & text & " (expected " & expected & ")"
  Else
    WScript.Echo "ok     " & text
  End If
  Err.Clear
End Sub

Sub CheckError(what, part)
  If Err.Number = 0 Or InStr(Err.Description, part) = 0 Then
    failures = failures + 1
    WScript.Echo "FAILED " & where & what & ": " & Hex(Err.Number) & " " & Err.Description & " (expected " & part & ")"
  Else
    WScript.Echo "ok     " & where & what & ": " & Err.Description
  End If
  Err.Clear
End Sub

Function Table()
  Dim r
  Set r = cn.Execute("SELECT ID, Name, Size FROM wine_test ORDER BY ID")
  Do While Not r.EOF
    If Err.Number <> 0 Then Exit Do
    Table = Table & r(0) & "/" & Replace(r(1) & "", umlaut, "U") & "/" & r(2) & " "
    r.MoveNext
  Loop
  r.Close
End Function

For Each location In Array(2, 3)          ' adUseServer, adUseClient
  Set cn = CreateObject("ADODB.Connection")
  cn.ConnectionString = "Driver={CAMWorks SQLite3 ODBC Driver};Database=" & WScript.Arguments(0)
  cn.CursorLocation = location
  cn.Open
  where = "location " & location & ", "
  Check "open", cn.State, 1
  If cn.State <> 1 Then WScript.Quit 1
  cn.Execute "DROP TABLE IF EXISTS wine_test"
  cn.Execute "CREATE TABLE wine_test (ID INTEGER PRIMARY KEY, Name TEXT, Size REAL)"

  For Each lock In Array(2, 3)            ' adLockPessimistic, adLockOptimistic
    where = "location " & location & ", lock " & lock & ", "
    Set rs = CreateObject("ADODB.Recordset")
    rs.Open "SELECT * FROM wine_test", cn, 1, lock
    For i = 1 To 5
      rs.AddNew
      rs.Fields("ID").Value = i
      rs.Fields("Name").Value = umlaut & i
      If i <> 3 Then rs.Fields("Size").Value = i / 4
      rs.Update
    Next
    Check "add", rs.RecordCount, 5
    rs.MoveFirst
    rs.Fields("Name").Value = "changed"
    rs.Update
    rs.MoveNext
    rs.Delete
    Check "delete", rs.RecordCount, 4
    rs.MoveNext
    Check "next", rs.Fields(0).Value & " " & IsNull(rs.Fields(2).Value), "3 True"
    rs.MovePrevious
    Check "previous", rs.Fields(1).Value, "changed"
    rs.MoveLast
    Check "last", rs.Fields(0).Value, 5
    rs.Find "ID = 3", 0, 1, 1
    Check "find", rs.Fields(0).Value, 3
    rs.AddNew
    rs.Fields("ID").Value = 4
    rs.Update
    CheckError "duplicate key", "UNIQUE constraint failed"
    rs.CancelUpdate
    rs.Close
    Check "table", Table(), "1/changed/" & 0.25 & " 3/U3/ 4/U4/1 5/U5/" & 1.25 & " "
    cn.Execute "DELETE FROM wine_test"
  Next

  where = "location " & location & ", command, "
  Set cmd = CreateObject("ADODB.Command")
  Set cmd.ActiveConnection = cn
  cmd.CommandText = "INSERT INTO wine_test (ID, Name, Size) VALUES (?, ?, ?)"
  cmd.Parameters.Append cmd.CreateParameter("id", 3, 1, 4, 1)
  cmd.Parameters.Append cmd.CreateParameter("name", 202, 1, 50, "it's " & umlaut)
  cmd.Parameters.Append cmd.CreateParameter("size", 5, 1, 8, 1.5)
  cmd.Execute n
  Check "insert", n, 1
  cmd.Parameters("id").Value = 2
  cmd.Parameters("size").Value = Null
  cmd.Execute
  cmd.Execute n, Array(3, "third", 3.5)
  Check "values as an array", Table(), "1/it's U/" & 1.5 & " 2/it's U/ 3/third/" & 3.5 & " "

  Set cmd = CreateObject("ADODB.Command")
  cmd.ActiveConnection = cn
  cmd.CommandText = "SELECT * FROM wine_test WHERE ID >= ? ORDER BY ID"
  cmd.Parameters.Append cmd.CreateParameter("first", 3, 1, 4, 2)
  Set rs = cmd.Execute
  Check "select", rs.Fields(0).Value, 2
  rs.Close
  cmd.Parameters(0).Value = 99
  Set rs = cmd.Execute
  Check "nothing found", rs.EOF & " " & rs.BOF, "True True"
  rs.Close
  cmd.Parameters(0).Value = 3
  Set rs = CreateObject("ADODB.Recordset")
  rs.Open cmd, , 1, 3
  rs.Fields("Name").Value = "through a command"
  rs.Update
  rs.Close
  Check "change", cn.Execute("SELECT Name FROM wine_test WHERE ID = 3").Fields(0).Value, "through a command"
  cmd.CommandText = "SELECT ID FROM nowhere"
  Set rs = cmd.Execute
  CheckError "wrong statement", "no such table"

  cn.Execute "DROP TABLE wine_test"
  cn.Close
  Check "close", cn.State, 0
Next
WScript.Echo failures + 0 & " failures"
WScript.Quit failures
