' Connects to the running SOLIDWORKS through COM and prints its version.
Set sw = CreateObject("SldWorks.Application")
WScript.Echo "SOLIDWORKS revision: " & sw.RevisionNumber
WScript.Echo "Open documents: " & sw.GetDocumentCount
