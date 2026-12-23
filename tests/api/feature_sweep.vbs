' feature_sweep.vbs - exercise SOLIDWORKS sketch entities, features, drawings, assemblies and
' exports through the API in the running SOLIDWORKS session; prints PASS/FAIL per item and writes
' sweep-results.txt plus the saved/exported files to the output folder.
'
'   wine cscript //nologo feature_sweep.vbs <output folder (Windows path)>
'   (tests/run-api-sweep.sh does this for you)
'
' Every test starts from a new part made from the default template. Lengths are in metres.
' VBScript cannot pass typed arrays or ByRef numbers, so the API calls that need them (splines,
' mates, SaveAs with error codes) are left to the UI checks in docs/STATUS.md.
Option Explicit

Const swDefaultTemplatePart = 8, swDefaultTemplateAssembly = 9, swDefaultTemplateDrawing = 10
Const swInputDimValOnCreate = 10, swAutoNormalToSketchMode = 477
' 2*pi to full double precision. A truncated value (6.283185307) makes a "full" revolve stop
' ~1e-8 rad short of 360 degrees, leaving a gap below Parasolid's tolerance at the profile plane;
' cuts through that gap then fail with "geometric condition".
Const PI2 = 6.283185307179586

Dim sw, tmplPart, tmplAsm, tmplDrw, outDir, fso, logf, nPass, nFail, oldInputDim, oldNormalToSketch
Dim restoreInputDim, restoreNormalToSketch, connected
Dim sweepDocs(), documentCount
documentCount = 0

Sub RunSweep()
    Set sw = GetObject(, "SldWorks.Application")
    connected = True
    Set fso = CreateObject("Scripting.FileSystemObject")
    outDir = WScript.Arguments(0)
    If Not fso.FolderExists(outDir) Then fso.CreateFolder outDir
    Set logf = fso.CreateTextFile(outDir & "\sweep-results.txt", False)
    tmplPart = sw.GetUserPreferenceStringValue(swDefaultTemplatePart)
    tmplAsm = sw.GetUserPreferenceStringValue(swDefaultTemplateAssembly)
    tmplDrw = sw.GetUserPreferenceStringValue(swDefaultTemplateDrawing)
    nPass = 0 : nFail = 0
    oldInputDim = sw.GetUserPreferenceToggle(swInputDimValOnCreate)
    oldNormalToSketch = sw.GetUserPreferenceToggle(swAutoNormalToSketchMode)

    restoreInputDim = True
    If Not SetToggle(swInputDimValOnCreate, False) Then
        Err.Raise vbObjectError + 1, "feature_sweep", "Could not turn off dimension input"
    End If
    ' Coordinate selections pick along the view direction. Keep the view from turning normal to
    ' each new sketch (on by default in 2026), or faces end up edge-on and cannot be picked.
    restoreNormalToSketch = True
    If Not SetToggle(swAutoNormalToSketchMode, False) Then
        Err.Raise vbObjectError + 1, "feature_sweep", "Could not turn off automatic sketch view rotation"
    End If

    TestSketchEntities
    TestExtrudeCutFilletChamfer
    TestShellDraftDome
    TestRevolvePatternMirror
    TestLinearPattern
    TestSweepLoftHelix
    TestSheetMetalAndText
    TestDocuments
End Sub

' ISldWorks.SetUserPreferenceToggle returns nothing, so read the setting back.
Function SetToggle(preference, value)
    sw.SetUserPreferenceToggle preference, value
    SetToggle = (sw.GetUserPreferenceToggle(preference) = value)
End Function

Function RestoreToggle(preference, originalValue, name)
    Dim detail
    On Error Resume Next
    RestoreToggle = SetToggle(preference, originalValue)
    detail = ErrText()
    If detail <> "" Or Not RestoreToggle Then
        If detail <> "" Then detail = " " & detail
        WScript.Echo "Could not restore " & name & detail
        RestoreToggle = False
    End If
End Function

Sub Report(name, ok, detail)
    Dim line
    If ok Then
        line = "PASS  " & name : nPass = nPass + 1
    Else
        line = "FAIL  " & name & "  " & detail : nFail = nFail + 1
    End If
    WScript.Echo line
    logf.WriteLine line
End Sub

Function ErrText()
    If Err.Number <> 0 Then ErrText = "(error " & Hex(Err.Number) & ": " & Err.Description & ")" Else ErrText = ""
    Err.Clear
End Function

Function IsObj(o)
    IsObj = False
    If IsObject(o) Then
        If Not o Is Nothing Then IsObj = True
    End If
End Function

Function NewPart()
    Set NewPart = NewSweepDocument(tmplPart, 0, 0, 0)
End Function

Function NewSweepDocument(template, paperSize, width, height)
    Dim d
    Set d = sw.NewDocument(template, paperSize, width, height)
    If IsObj(d) Then
        ReDim Preserve sweepDocs(documentCount)
        Set sweepDocs(documentCount) = d
        documentCount = documentCount + 1
    End If
    Set NewSweepDocument = d
End Function

Sub CloseDoc(d)
    Dim i
    If Not IsObj(d) Then Exit Sub
    For i = documentCount - 1 To 0 Step -1
        If d Is sweepDocs(i) Then
            If TryCloseDoc(d) Then Set sweepDocs(i) = Nothing
            Exit Sub
        End If
    Next
End Sub

Function TryCloseDoc(d)
    Dim title, detail
    TryCloseDoc = False
    On Error Resume Next
    title = d.GetTitle()
    detail = ErrText()
    If Len(Trim(title & "")) = 0 Then
        If detail <> "" Then detail = " " & detail
        WScript.Echo "Could not read the title of a sweep document" & detail
        Exit Function
    End If
    ' An empty name would close the active document, which may belong to the user.
    sw.CloseDoc title
    detail = ErrText()
    If detail <> "" Then
        WScript.Echo "Could not close sweep document " & title & " " & detail
        Exit Function
    End If
    TryCloseDoc = True
End Function

Function CloseRemainingDocs()
    Dim i
    CloseRemainingDocs = True
    For i = documentCount - 1 To 0 Step -1
        If IsObj(sweepDocs(i)) Then
            If Not TryCloseDoc(sweepDocs(i)) Then CloseRemainingDocs = False
            Set sweepDocs(i) = Nothing
        End If
    Next
End Function

Function SelPlane(d, nm, append, mark)
    SelPlane = d.Extension.SelectByID2(nm, "PLANE", 0, 0, 0, append, mark, Nothing, 0)
End Function

Function Sel(d, typ, x, y, z, append, mark)
    Sel = d.Extension.SelectByID2("", typ, x, y, z, append, mark, Nothing, 0)
End Function

' sketch on whatever is selected; entities go straight to the database (no inference snapping)
Sub BeginSketch(d)
    d.SketchManager.InsertSketch True
    d.SketchManager.AddToDB = True
End Sub

Sub EndSketch(d)
    d.SketchManager.AddToDB = False
    d.SketchManager.InsertSketch True
End Sub

Function LastFeat(d)
    Set LastFeat = d.FeatureByPositionReverse(0)
End Function

' select the last feature (normally the sketch just closed) for the next feature
Sub SelLast(d, mark)
    d.ClearSelection2 True
    LastFeat(d).Select2 False, mark
End Sub

Function Extrude(d, depth)
    SelLast d, 0
    Set Extrude = d.FeatureManager.FeatureExtrusion2(True, False, False, 0, 0, depth, 0.01, False, False, False, _
        False, 0, 0, False, False, False, False, True, True, True, 0, 0, False)
End Function

Function CutBlind(d, depth)
    SelLast d, 0
    Set CutBlind = d.FeatureManager.FeatureCut4(True, False, False, 0, 0, depth, depth, False, False, False, False, 0, 0, _
        False, False, False, False, False, True, True, True, True, False, 0, 0, False, False)
End Function

' box x[0,0.06] y[0,0.04] z[0,0.02] (Front plane = XY, extruded along +Z)
Function MakeBox(d)
    SelPlane d, "Front Plane", False, 0
    BeginSketch d
    d.SketchManager.CreateCornerRectangle 0, 0, 0, 0.06, 0.04, 0
    EndSketch d
    Set MakeBox = Extrude(d, 0.02)
End Function

' disk: a 40 x 10 mm rectangle revolved about the Y axis (centerline on the Front plane)
Function MakeDisk(d)
    SelPlane d, "Front Plane", False, 0
    BeginSketch d
    d.SketchManager.CreateCenterLine 0, -0.05, 0, 0, 0.05, 0
    d.SketchManager.CreateCornerRectangle 0, 0, 0, 0.04, 0.01, 0
    EndSketch d
    SelLast d, 0
    Set MakeDisk = d.FeatureManager.FeatureRevolve2(True, True, False, False, False, False, 0, 0, PI2, 0, False, False, _
        0, 0, 0, 0, 0, True, True, True)
End Function

Function FeatCount(d)
    FeatCount = d.GetFeatureCount()
End Function

' Run a feature command the way a click does (opens its PropertyManager with the current selection)
' and press OK. For features whose old one-call API methods (ModelDoc2.InsertDome, ...) no longer
' create anything. Returns True when a feature was added.
Const swCommands_PmOK = -2
Function CmdOK(d, cmdId)
    Dim n
    n = FeatCount(d)
    sw.RunCommand cmdId, ""
    sw.RunCommand swCommands_PmOK, ""
    CmdOK = FeatCount(d) > n
End Function

' ---------------------------------------------------------------- sketch entities
Sub TestSketchEntities()
    Dim d, sm, r
    Set d = NewPart()
    SelPlane d, "Front Plane", False, 0
    Set sm = d.SketchManager
    BeginSketch d
    On Error Resume Next
    Report "sketch: line", IsObj(sm.CreateLine(0, 0, 0, 0.02, 0.01, 0)), ErrText()
    Report "sketch: centerline", IsObj(sm.CreateCenterLine(0, -0.05, 0, 0, 0.05, 0)), ErrText()
    r = Empty : r = sm.CreateCornerRectangle(0.03, 0, 0, 0.05, 0.02, 0)
    Report "sketch: corner rectangle", IsArray(r), ErrText()
    r = Empty : r = sm.CreateCenterRectangle(0.08, 0.01, 0, 0.09, 0.02, 0)
    Report "sketch: center rectangle", IsArray(r), ErrText()
    r = Empty : r = sm.Create3PointCornerRectangle(0.1, 0, 0, 0.12, 0, 0, 0.12, 0.01, 0)
    Report "sketch: 3-point corner rectangle", IsArray(r), ErrText()
    r = Empty : r = sm.CreateParallelogram(0.14, 0, 0, 0.16, 0, 0, 0.17, 0.01, 0)
    Report "sketch: parallelogram", IsArray(r), ErrText()
    Report "sketch: circle", IsObj(sm.CreateCircleByRadius(0, 0.06, 0, 0.008)), ErrText()
    Report "sketch: center arc", IsObj(sm.CreateArc(0.03, 0.06, 0, 0.04, 0.06, 0, 0.03, 0.07, 0, 1)), ErrText()
    Report "sketch: 3-point arc", IsObj(sm.Create3PointArc(0.06, 0.06, 0, 0.08, 0.06, 0, 0.07, 0.07, 0)), ErrText()
    Report "sketch: ellipse", IsObj(sm.CreateEllipse(0.1, 0.06, 0, 0.115, 0.06, 0, 0.1, 0.067, 0)), ErrText()
    r = Empty : r = sm.CreatePolygon(0.14, 0.06, 0, 0.15, 0.06, 0, 6, True)
    Report "sketch: polygon", IsArray(r), ErrText()
    Report "sketch: slot", IsObj(sm.CreateSketchSlot(0, 0, 0.006, 0, 0.1, 0, 0.03, 0.1, 0, 0, 0, 0, 1, False)), ErrText()
    Report "sketch: point", IsObj(sm.CreatePoint(0.12, 0.1, 0)), ErrText()
    Report "sketch: text", IsObj(d.InsertSketchText(0.14, 0.1, 0, "SW", 0, 0, 0, 100, 100)), ErrText()
    Sel d, "SKETCHPOINT", 0.05, 0.02, 0, False, 0
    Report "sketch: fillet", IsObj(sm.CreateFillet(0.002, 1)), ErrText()
    Sel d, "SKETCHPOINT", 0.03, 0.02, 0, False, 0
    Report "sketch: chamfer", IsObj(sm.CreateChamfer(1, 0.002, 0.002)), ErrText()
    On Error GoTo 0
    EndSketch d
    CloseDoc d
End Sub

' ---------------------------------------------------------------- features
Sub TestExtrudeCutFilletChamfer()
    Dim d, f, n
    On Error Resume Next
    Set d = NewPart()
    Set f = Nothing : Set f = MakeBox(d)
    Report "feature: extruded boss", IsObj(f), ErrText()
    Sel d, "FACE", 0.03, 0.02, 0.02, False, 0
    BeginSketch d
    d.SketchManager.CreateCircleByRadius 0.03, 0.02, 0, 0.008
    EndSketch d
    Set f = Nothing : Set f = CutBlind(d, 0.01)
    Report "feature: extruded cut", IsObj(f), ErrText()
    n = FeatCount(d)
    Sel d, "EDGE", 0.06, 0.02, 0.02, False, 1
    d.FeatureFillet3 0.003, False, 0, 0, 0, 0, 0, False, False
    Report "feature: fillet", FeatCount(d) > n, ErrText()
    n = FeatCount(d)
    Sel d, "EDGE", 0.0, 0.02, 0.02, False, 0
    Set f = Nothing : Set f = d.FeatureManager.InsertFeatureChamfer(4, 1, 0.002, 0.785398, 0, 0, 0, 0)
    Report "feature: chamfer", IsObj(f) Or FeatCount(d) > n, ErrText()
    n = FeatCount(d)
    Sel d, "FACE", 0.03, 0.04, 0.01, False, 0
    ' ModelDoc2.SimpleHole2 (older API) no longer creates anything in 2026; the FeatureManager one works
    Set f = Nothing
    Set f = d.FeatureManager.SimpleHole2(0.004, True, False, False, 0, 0, 0.01, 0, False, False, False, False, 0, 0, _
        False, False, False, False, True, True, False, False, False)
    Report "feature: simple hole", IsObj(f) Or FeatCount(d) > n, ErrText()
    CloseDoc d
End Sub

Sub TestShellDraftDome()
    Dim d, n, f
    On Error Resume Next
    Set d = NewPart() : MakeBox d
    n = FeatCount(d)
    Sel d, "FACE", 0.03, 0.02, 0.02, False, 0
    d.InsertFeatureShell 0.002, False
    Report "feature: shell", FeatCount(d) > n, ErrText()
    CloseDoc d
    Set d = NewPart() : MakeBox d
    n = FeatCount(d)
    Sel d, "FACE", 0.03, 0.02, 0, False, 1          ' neutral plane: back face
    Sel d, "FACE", 0.06, 0.02, 0.01, True, 2        ' faces to draft
    Sel d, "FACE", 0, 0.02, 0.01, True, 2
    Set f = Nothing : Set f = d.FeatureManager.InsertMultiFaceDraft(0.0523599, False, False, 0, False, False)
    Report "feature: draft", IsObj(f) Or FeatCount(d) > n, ErrText()
    n = FeatCount(d)
    Sel d, "FACE", 0.03, 0.02, 0.02, False, 0
    ' ModelDoc2.InsertDome does nothing in 2026 (no IFeatureManager equivalent): use the command
    Report "feature: dome (command)", CmdOK(d, 137), ErrText()
    CloseDoc d
End Sub

Function AxisFeature(d)
    Dim f
    Set AxisFeature = Nothing
    Set f = d.FirstFeature
    Do While IsObj(f)
        If f.GetTypeName2 = "RefAxis" Then Set AxisFeature = f
        Set f = f.GetNextFeature
    Loop
End Function

Sub TestRevolvePatternMirror()
    Dim d, f, hole, n
    On Error Resume Next
    Set d = NewPart()
    Set f = Nothing : Set f = MakeDisk(d)
    Report "feature: revolved boss", IsObj(f), ErrText()
    ' revolved cut: a groove in the rim
    SelPlane d, "Front Plane", False, 0
    BeginSketch d
    d.SketchManager.CreateCenterLine 0, -0.05, 0, 0, 0.05, 0
    d.SketchManager.CreateCornerRectangle 0.03, 0.007, 0, 0.035, 0.012, 0
    EndSketch d
    SelLast d, 0
    Set f = Nothing
    Set f = d.FeatureManager.FeatureRevolve2(True, True, False, True, False, False, 0, 0, PI2, 0, False, False, _
        0, 0, 0, 0, 0, True, True, True)
    Report "feature: revolved cut", IsObj(f), ErrText()
    ' a failed revolved cut can leave its sketch open: start the remaining tests on a fresh disk
    CloseDoc d
    Set d = NewPart()
    Set f = Nothing : Set f = MakeDisk(d)
    ' hole through the disk: sketch on the Top plane, through all in both directions
    SelPlane d, "Top Plane", False, 0
    BeginSketch d
    d.SketchManager.CreateCircleByRadius 0.022, 0, 0, 0.003
    EndSketch d
    SelLast d, 0
    Set hole = Nothing
    ' the sketch plane is the disk's bottom face: cut through all in the reversed direction (Dir=True), up
    ' into the disk (FeatureCut4's 2nd argument "Flip" is the side to cut, the 3rd "Dir" the direction)
    Set hole = d.FeatureManager.FeatureCut4(True, False, True, 1, 0, 0.01, 0.01, False, False, False, False, 0, 0, _
        False, False, False, False, False, True, True, True, True, False, 0, 0, False, False)
    Report "feature: cut through all", IsObj(hole), ErrText()
    If Not IsObj(hole) Then CloseDoc d : Exit Sub
    n = FeatCount(d)
    d.ClearSelection2 True
    hole.Select2 False, 1
    SelPlane d, "Right Plane", True, 2
    Set f = Nothing : Set f = d.FeatureManager.InsertMirrorFeature2(False, False, False, False, 0)
    Report "feature: mirror", IsObj(f) Or FeatCount(d) > n, ErrText()
    d.ClearSelection2 True
    ' the disk's axis (Y): Front plane x Right plane
    SelPlane d, "Front Plane", False, 0
    SelPlane d, "Right Plane", True, 0
    n = FeatCount(d)
    d.InsertAxis2 True
    Report "reference: axis", FeatCount(d) > n, ErrText()
    n = FeatCount(d)
    d.ClearSelection2 True
    hole.Select2 False, 4
    AxisFeature(d).Select2 True, 1
    Set f = Nothing
    Set f = d.FeatureManager.FeatureCircularPattern5(4, PI2, False, "NULL", False, True, False, False, False, False, 1, 0, "NULL", False)
    Report "feature: circular pattern", IsObj(f) Or FeatCount(d) > n, ErrText()
    CloseDoc d
End Sub

Sub TestLinearPattern()
    Dim d, f, hole, n
    On Error Resume Next
    Set d = NewPart() : MakeBox d
    Sel d, "FACE", 0.03, 0.02, 0.02, False, 0
    BeginSketch d
    d.SketchManager.CreateCircleByRadius 0.01, 0.02, 0, 0.003
    EndSketch d
    Set hole = Nothing : Set hole = CutBlind(d, 0.01)
    n = FeatCount(d)
    d.ClearSelection2 True
    Sel d, "EDGE", 0.03, 0, 0.02, False, 1
    hole.Select2 True, 4
    Set f = Nothing
    Set f = d.FeatureManager.FeatureLinearPattern5(3, 0.015, 1, 0.01, False, False, "NULL", "NULL", False, False, False, _
        False, False, False, False, False, False, False, 0, 0, False, False)
    Report "feature: linear pattern", IsObj(f) Or FeatCount(d) > n, ErrText()
    CloseDoc d
End Sub

Sub TestSweepLoftHelix()
    Dim d, f, path, prof, s1, s2, n
    On Error Resume Next
    ' sweep: a line + tangent arc path on Front, a circle profile on Top at the path start
    Set d = NewPart()
    SelPlane d, "Front Plane", False, 0
    BeginSketch d
    d.SketchManager.CreateLine 0, 0, 0, 0, 0.05, 0
    d.SketchManager.CreateTangentArc 0, 0.05, 0, 0.03, 0.08, 0, 1
    EndSketch d
    Set path = LastFeat(d)
    SelPlane d, "Top Plane", False, 0
    BeginSketch d
    d.SketchManager.CreateCircleByRadius 0, 0, 0, 0.005
    EndSketch d
    Set prof = LastFeat(d)
    d.ClearSelection2 True
    prof.Select2 False, 1
    path.Select2 True, 4
    Set f = Nothing
    Set f = d.FeatureManager.InsertProtrusionSwept4(False, 0, 0, 0, False, 0, 0, False, 0, 0, 0, 0, True, True, True, _
        0, True, False, 0, 0)
    Report "feature: sweep", IsObj(f), ErrText()
    CloseDoc d
    ' loft: a circle on Front to a square on a plane 30 mm in front of it
    Set d = NewPart()
    SelPlane d, "Front Plane", False, 0
    BeginSketch d
    d.SketchManager.CreateCircleByRadius 0, 0, 0, 0.02
    EndSketch d
    Set s1 = LastFeat(d)
    d.ClearSelection2 True
    SelPlane d, "Front Plane", False, 0
    Set f = Nothing : Set f = d.FeatureManager.InsertRefPlane(8, 0.03, 0, 0, 0, 0)
    Report "reference: offset plane", IsObj(f), ErrText()
    d.ClearSelection2 True
    f.Select2 False, 0
    BeginSketch d
    d.SketchManager.CreateCenterRectangle 0, 0, 0, 0.01, 0.01, 0
    EndSketch d
    Set s2 = LastFeat(d)
    d.ClearSelection2 True
    s1.Select2 False, 1
    s2.Select2 True, 1
    Set f = Nothing
    Set f = d.FeatureManager.InsertProtrusionBlend2(False, True, False, 1, 0, 0, 1, 1, True, True, False, 0, 0, 0, _
        True, True, True, 0)
    Report "feature: loft", IsObj(f), ErrText()
    CloseDoc d
    ' helix on a circle
    Set d = NewPart()
    SelPlane d, "Top Plane", False, 0
    BeginSketch d
    d.SketchManager.CreateCircleByRadius 0, 0, 0, 0.01
    EndSketch d
    SelLast d, 0
    n = FeatCount(d)
    d.InsertHelix False, True, False, False, 0, 0.05, 0.005, 10, 0, 0
    Report "curve: helix", FeatCount(d) > n, ErrText()
    CloseDoc d
End Sub

Sub TestSheetMetalAndText()
    Dim d, f, n, ok
    On Error Resume Next
    Set d = NewPart()
    SelPlane d, "Front Plane", False, 0
    BeginSketch d
    d.SketchManager.CreateCornerRectangle 0, 0, 0, 0.06, 0.04, 0
    EndSketch d
    SelLast d, 0
    n = FeatCount(d)
    Set f = Nothing
    ' InsertSheetMetalBaseFlange2 returns Nothing here (also with a CustomBendAllowance); the command works
    ok = CmdOK(d, 320)
    Report "sheet metal: base flange (command)", ok, ErrText()
    CloseDoc d
    Set d = NewPart()
    SelPlane d, "Front Plane", False, 0
    BeginSketch d
    d.InsertSketchText 0, 0, 0, "Linux", 0, 0, 0, 100, 100
    EndSketch d
    Set f = Nothing : Set f = Extrude(d, 0.002)
    Report "feature: extruded sketch text", IsObj(f), ErrText()
    CloseDoc d
End Sub

' ---------------------------------------------------------------- documents and exports
Function SaveTo(d, path, opts)
    Dim rc
    If fso.FileExists(path) Then
        Err.Raise vbObjectError + 2, "feature_sweep", "Output already exists: " & path
    End If
    rc = -1
    rc = d.SaveAs3(path, 0, opts)
    SaveTo = (rc = 0) And fso.FileExists(path)
End Function

Sub TestDocuments()
    Dim d, partPath, drw, asm, comp, ext, ok, saved
    On Error Resume Next
    Set d = NewPart() : MakeBox d
    partPath = outDir & "\sweep-box.SLDPRT"
    saved = False : saved = SaveTo(d, partPath, 1)
    Report "save: SLDPRT", saved, ErrText()
    For Each ext In Array("STEP", "IGS", "X_T", "X_B", "STL", "3MF", "SAT", "EPRT", "PDF")
        Report "export: " & ext, SaveTo(d, outDir & "\sweep-box." & LCase(ext), 3), ErrText()
    Next
    If Not saved Then CloseDoc d : Exit Sub
    ' keep the part open: drawings and assemblies reference it

    Set drw = Nothing : Set drw = NewSweepDocument(tmplDrw, 12, 0.42, 0.297)
    Report "drawing: new", IsObj(drw), ErrText()
    ok = False : ok = drw.Create3rdAngleViews2(partPath)
    Report "drawing: standard 3 views", ok, ErrText()
    Report "drawing: isometric model view", IsObj(drw.CreateDrawViewFromModelView3(partPath, "*Isometric", 0.32, 0.2, 0)), ErrText()
    For Each ext In Array("PDF", "DXF", "DWG", "SLDDRW")
        Report "drawing save/export: " & ext, SaveTo(drw, outDir & "\sweep-box-drawing." & LCase(ext), 3), ErrText()
    Next
    CloseDoc drw

    Set asm = Nothing : Set asm = NewSweepDocument(tmplAsm, 0, 0, 0)
    Report "assembly: new", IsObj(asm), ErrText()
    Set comp = Nothing : Set comp = asm.AddComponent5(partPath, 0, "", False, "", 0, 0, 0)
    Report "assembly: insert component", IsObj(comp), ErrText()
    Set comp = Nothing : Set comp = asm.AddComponent5(partPath, 0, "", False, "", 0.1, 0, 0)
    Report "assembly: insert second component", IsObj(comp), ErrText()
    Report "assembly: save", SaveTo(asm, outDir & "\sweep-assembly.sldasm", 1), ErrText()
    Report "assembly: export STEP", SaveTo(asm, outDir & "\sweep-assembly.step", 3), ErrText()
    CloseDoc asm
    CloseDoc d
End Sub

Dim sweepError, restored, documentsClosed
On Error Resume Next
RunSweep
sweepError = ErrText()
On Error GoTo 0

documentsClosed = CloseRemainingDocs()
restored = True
If restoreInputDim Then
    If Not RestoreToggle(swInputDimValOnCreate, oldInputDim, "dimension input") Then restored = False
End If
If restoreNormalToSketch Then
    If Not RestoreToggle(swAutoNormalToSketchMode, oldNormalToSketch, "automatic sketch view rotation") Then restored = False
End If
If sweepError <> "" Or Not documentsClosed Or Not restored Then
    If Not connected Then WScript.Echo "Start SOLIDWORKS in this Wine prefix and wait for its main window. The sweep requires Wine patch 0019."
    If sweepError <> "" Then WScript.Echo "API sweep stopped " & sweepError
    If IsObj(logf) Then logf.Close
    WScript.Quit 2
End If
logf.WriteLine "TOTAL pass " & nPass & " fail " & nFail
logf.Close
WScript.Echo "TOTAL pass " & nPass & " fail " & nFail
