' seam_cut.vbs: cuts across the seam of a revolved disk, with 2*pi exact or truncated.
'
' Run with SOLIDWORKS open:
'   Linux:    bin/sw-wine wine cscript //nologo tests/api/seam_cut.vbs [truncated]
'   Windows:  cscript //nologo seam_cut.vbs [truncated]
'
' Each case makes a new part: a disk (radius 40 mm, 10 mm thick) revolved 360 degrees from a rectangle
' on the Front plane, then one cut. With 2*pi to full precision every case works. With "truncated"
' the revolve angle is 6.283185307, about 1e-8 rad short of a full turn: the disk keeps a gap below
' Parasolid's tolerance at the Front plane (+X side), and the cases marked "seam" fail with
' "Operation failed due to geometric condition". Closes every document it makes and restores the
' settings it changes.
Option Explicit
Dim PI2, sw, d, t, f, autoNormal, inputDims
PI2 = 8 * Atn(1)
If WScript.Arguments.Count > 0 Then If WScript.Arguments(0) = "truncated" Then PI2 = 6.283185307
Set sw = CreateObject("SldWorks.Application")
autoNormal = sw.GetUserPreferenceToggle(477)   ' swAutoNormalToSketchMode: would turn the view
inputDims = sw.GetUserPreferenceToggle(10)     ' swInputDimValOnCreate: would open dimension boxes
sw.SetUserPreferenceToggle 477, False
sw.SetUserPreferenceToggle 10, False
t = sw.GetUserPreferenceStringValue(8)         ' default part template

Sub Sk(plane)
  d.ClearSelection2 True
  d.Extension.SelectByID2 plane, "PLANE", 0, 0, 0, False, 0, Nothing, 0
  d.SketchManager.InsertSketch True : d.SketchManager.AddToDB = True
End Sub
Sub EndSk()
  d.SketchManager.AddToDB = False : d.SketchManager.InsertSketch True
  d.ClearSelection2 True : d.FeatureByPositionReverse(0).Select2 False, 0
End Sub
Sub NewDisk()
  Set d = sw.NewDocument(t, 0, 0, 0)
  Sk "Front Plane"
  d.SketchManager.CreateCenterLine 0, -0.05, 0, 0, 0.05, 0
  d.SketchManager.CreateCornerRectangle 0, 0, 0, 0.04, 0.01, 0
  EndSk
  d.FeatureManager.FeatureRevolve2 True, True, False, False, False, False, 0, 0, PI2, 0, False, False, 0, 0, 0, 0, 0, True, True, True
End Sub
Sub Report(label, ok)
  If ok Then WScript.Echo "ok    " & label Else WScript.Echo "FAIL  " & label
  sw.CloseDoc d.GetTitle
End Sub
' extruded cut, through all in both directions, of rectangle (x1,y1)-(x2,y2) sketched on a plane
Sub ExtCut(label, plane, x1, y1, x2, y2)
  NewDisk
  Sk plane
  d.SketchManager.CreateCornerRectangle x1, y1, 0, x2, y2, 0
  EndSk
  Set f = d.FeatureManager.FeatureCut4(False, False, False, 1, 1, 0.01, 0.01, False, False, False, False, 0, 0, _
        False, False, False, False, False, True, True, True, True, False, 0, 0, False, False)
  Report label, Not f Is Nothing
End Sub
' revolved cut of a small rectangle across the rim, 180 degrees
Sub RevCut(label)
  NewDisk
  Sk "Front Plane"
  d.SketchManager.CreateCenterLine 0, -0.05, 0, 0, 0.05, 0
  d.SketchManager.CreateCornerRectangle 0.035, 0.003, 0, 0.045, 0.006, 0
  EndSk
  Set f = d.FeatureManager.FeatureRevolve2(True, True, False, True, False, False, 0, 0, PI2 / 2, 0, False, False, 0, 0, 0, 0, 0, True, True, True)
  Report label, Not f Is Nothing
End Sub

WScript.Echo "SOLIDWORKS " & sw.RevisionNumber & ", revolve angle " & PI2
' Front plane: sketch x = model X, sketch y = model Y. Top plane: sketch x = model X, sketch y = -Z.
ExtCut "seam: Front-plane cut across the rim at +X", "Front Plane", 0.035, 0.003, 0.045, 0.006
ExtCut "Front-plane cut across the rim at -X", "Front Plane", -0.045, 0.003, -0.035, 0.006
ExtCut "Right-plane cut across the rim at +Z", "Right Plane", 0.035, 0.003, 0.045, 0.006
ExtCut "seam: Top-plane hole at x = 20 mm crossing z = 0", "Top Plane", 0.018, -0.002, 0.022, 0.002
ExtCut "Top-plane hole at x = 20 mm, 10 mm away from z = 0", "Top Plane", 0.018, 0.008, 0.022, 0.012
RevCut "seam: revolved cut, 180 degrees, across the rim"

sw.SetUserPreferenceToggle 477, autoNormal
sw.SetUserPreferenceToggle 10, inputDims
