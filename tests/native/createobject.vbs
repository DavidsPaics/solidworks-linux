' A script can create an object that wants a site, for example an XML document.
' Wine's CreateObject failed in cscript.exe, because that host has no services to offer.
Dim document
Set document = CreateObject("MSXML2.DOMDocument.3.0")
document.loadXML "<a><b/></a>"
If document.documentElement.firstChild.nodeName <> "b" Then WScript.Quit 1
WScript.Echo "PASSED"
