// booltest.exe : Parasolid booleans through the SOLIDWORKS API (needs SOLIDWORKS running).
// Builds a disk (r 40 mm, 10 mm thick) by revolving a rectangle sketched on a plane, and the same disk
// as an analytic cylinder from the modeler, then subtracts/adds/intersects boxes across the rim with
// Body2.Operations2 and reports Parasolid's body check. "feat [sign]" uses a separate extruded body
// as the tool instead. Written to check boolean behaviour independently of the feature code.
// Build: csc booltest.cs        Run: booltest.exe [plane ...]   (default: "Front Plane" "Right Plane")
using System; using System.Reflection; using System.Runtime.InteropServices;
class P {
  static void Log(string s) { Console.WriteLine(s); Console.Out.Flush(); }
  static object Get(object o, string n) { return o.GetType().InvokeMember(n, BindingFlags.GetProperty, null, o, null); }
  static void Set(object o, string n, object v) { o.GetType().InvokeMember(n, BindingFlags.SetProperty, null, o, new[] { v }); }
  static object Call(object o, string n, params object[] a) { return o.GetType().InvokeMember(n, BindingFlags.InvokeMethod, null, o, a); }
  static object CallErr(object o, string n, out int err, params object[] a) {
    var args = new object[a.Length + 1]; Array.Copy(a, args, a.Length); args[a.Length] = 0;
    var mod = new ParameterModifier(args.Length); mod[a.Length] = true;
    object r = o.GetType().InvokeMember(n, BindingFlags.InvokeMethod, null, o, args, new[] { mod }, null, null);
    err = Convert.ToInt32(args[a.Length]); return r;
  }
  static readonly object Nothing = new DispatchWrapper(null);
  static object sw, modeler;

  static string Op(string label, object target, object tool, int type) {
    int err; object r = null;
    try { r = CallErr(Call(target, "Copy"), "Operations2", out err, type, Call(tool, "Copy")); }
    catch (Exception e) { return label + ": exception " + (e.InnerException != null ? e.InnerException.Message : e.Message); }
    var arr = r as object[]; int n = arr == null ? 0 : arr.Length;
    string faults = "";
    if (arr != null) foreach (var b in arr) faults += " check=" + Call(b, "Check2");
    return label + ": err=" + err + " bodies=" + n + faults;
  }

  static object RevolvedDisk(object doc, string plane) {
    object ext = Get(doc, "Extension"), skm = Get(doc, "SketchManager"), fm = Get(doc, "FeatureManager");
    Call(doc, "ClearSelection2", true);
    Call(ext, "SelectByID2", plane, "PLANE", 0.0, 0.0, 0.0, false, 0, Nothing, 0);
    Call(skm, "InsertSketch", true); Set(skm, "AddToDB", true);
    Call(skm, "CreateCenterLine", 0.0, -0.05, 0.0, 0.0, 0.05, 0.0);
    Call(skm, "CreateCornerRectangle", 0.0, 0.0, 0.0, 0.04, 0.01, 0.0);
    Set(skm, "AddToDB", false); Call(skm, "InsertSketch", true);
    Call(doc, "ClearSelection2", true);
    Call(Call(doc, "FeatureByPositionReverse", 0), "Select2", false, 0);
    object f = Call(fm, "FeatureRevolve2", true, true, false, false, false, false, 0, 0, 2 * Math.PI, 0.0,
                    false, false, 0.0, 0.0, 0, 0.0, 0.0, true, true, true);
    if (f == null) return null;
    var bodies = (object[])Call(doc, "GetBodies2", 0, false);
    return bodies[bodies.Length - 1];
  }

  // "feat": a separate extruded body (mid plane, crossing z = 0) as the tool, subtracted with
  // Operations2 and with the Combine feature
  static void Feat(string tmpl, double sx) {
    object doc = Call(sw, "NewDocument", tmpl, 0, 0.0, 0.0);
    object disk = RevolvedDisk(doc, "Front Plane");
    object ext = Get(doc, "Extension"), skm = Get(doc, "SketchManager"), fm = Get(doc, "FeatureManager");
    Call(doc, "ClearSelection2", true);
    Call(ext, "SelectByID2", "Front Plane", "PLANE", 0.0, 0.0, 0.0, false, 0, Nothing, 0);
    Call(skm, "InsertSketch", true); Set(skm, "AddToDB", true);
    Call(skm, "CreateCornerRectangle", sx * 0.035, 0.003, 0.0, sx * 0.045, 0.006, 0.0);
    Set(skm, "AddToDB", false); Call(skm, "InsertSketch", true);
    Call(doc, "ClearSelection2", true);
    Call(Call(doc, "FeatureByPositionReverse", 0), "Select2", false, 0);
    object f = Call(fm, "FeatureExtrusion3", true, false, false, 6 /* mid plane */, 0, 0.01, 0.01, false, false, false,
                    false, 0.0, 0.0, false, false, false, false, false /* no merge */, true, true, 0, 0.0, false);
    var bodies = (object[])Call(doc, "GetBodies2", 0, false);
    Log("separate tool extrusion: " + (f != null) + ", bodies " + bodies.Length);
    if (bodies.Length < 2) return;
    // the disk has 3 faces (two planes and a cylinder); the tool is the other body
    object a = bodies[0], b = bodies[1];
    if ((int)Call(a, "GetFaceCount") != 3) { object t = a; a = b; b = t; }
    foreach (var body in bodies) {
      string sf = "";
      foreach (var face in (object[])Call(body, "GetFaces")) {
        object srf = Call(face, "GetSurface"); sf += " " + Call(srf, "Identity");
      }
      Log("  body faces (surface identity):" + sf + "  check=" + Call(body, "Check2"));
    }
    Log(Op("Operations2 disk - tool (Copy)", a, b, 15902));
    Log(Op("Operations2 tool - disk (Copy)", b, a, 15902));
    Log(Op("Operations2 disk + tool (Copy)", a, b, 15903));
    int err; object r = null;
    try { r = CallErr(Call(a, "Copy2", true), "Operations2", out err, 15902, Call(b, "Copy2", true)); Log("Operations2 (Copy2 preserve IDs): err=" + err + " " + (r != null)); }
    catch (Exception e) { Log("Copy2: " + e.Message); }
    Call(doc, "ClearSelection2", true);
    object comb = Call(fm, "InsertCombineFeature", 15902, a, new object[] { b });
    Log("Combine subtract feature: " + (comb != null));
  }

  static int Main(string[] argv) {
    sw = Marshal.GetActiveObject("SldWorks.Application");
    modeler = Call(sw, "GetModeler");
    if (argv.Length > 0 && argv[0] == "feat") {
      Call(sw, "SetUserPreferenceToggle", 477, false); Call(sw, "SetUserPreferenceToggle", 10, false);
      Feat((string)Call(sw, "GetUserPreferenceStringValue", 8), argv.Length > 1 ? double.Parse(argv[1]) : 1.0); return 0;
    }
    string[] planes = argv.Length > 0 ? argv : new[] { "Front Plane", "Right Plane" };
    bool autoNormal = (bool)Call(sw, "GetUserPreferenceToggle", 477);
    Call(sw, "SetUserPreferenceToggle", 477, false);
    Call(sw, "SetUserPreferenceToggle", 10, false);
    string tmpl = (string)Call(sw, "GetUserPreferenceStringValue", 8);
    // box across the rim at +X (x 35..45 mm, y 3..6 mm, z -5..5 mm) and one at +Z (seam test)
    object boxX = Call(modeler, "CreateBodyFromBox3", new double[] { 0.04, 0.003, 0, 0, 1, 0, 0.01, 0.01, 0.003 });
    object boxZ = Call(modeler, "CreateBodyFromBox3", new double[] { 0, 0.003, 0.04, 0, 1, 0, 0.01, 0.01, 0.003 });
    // boxes with a face exactly on z = 0 (a Front-revolved disk's seam plane) and on x = 0
    object boxZ0 = Call(modeler, "CreateBodyFromBox3", new double[] { 0.04, 0.003, 0.005, 0, 1, 0, 0.01, 0.01, 0.003 });
    object boxX0 = Call(modeler, "CreateBodyFromBox3", new double[] { 0.005, 0.003, -0.04, 0, 1, 0, 0.01, 0.01, 0.003 });
    object cyl = Call(modeler, "CreateBodyFromCyl", new double[] { 0, 0, 0, 0, 1, 0, 0.04, 0.01 });
    Log("modeler bodies: boxX=" + (boxX != null) + " boxZ=" + (boxZ != null) + " cyl=" + (cyl != null));
    Log("cylinder check=" + Call(cyl, "Check2"));
    Log(Op("cyl - boxX", cyl, boxX, 15902));
    Log(Op("cyl - boxZ", cyl, boxZ, 15902));
    Log(Op("cyl + boxX", cyl, boxX, 15903));
    Log(Op("cyl - boxZ0 (face on z=0)", cyl, boxZ0, 15902));
    Log(Op("cyl - boxX0 (face on x=0)", cyl, boxX0, 15902));
    foreach (var plane in planes) {
      object doc = Call(sw, "NewDocument", tmpl, 0, 0.0, 0.0);
      object disk = RevolvedDisk(doc, plane);
      if (disk == null) { Log(plane + ": revolve failed"); continue; }
      Log(plane + " disk check=" + Call(disk, "Check2") + " faces=" + Call(disk, "GetFaceCount"));
      Log(Op(plane + " disk - boxX", disk, boxX, 15902));
      Log(Op(plane + " disk - boxZ", disk, boxZ, 15902));
      Log(Op(plane + " disk + boxX", disk, boxX, 15903));
      Log(Op(plane + " disk - boxZ0 (face on z=0)", disk, boxZ0, 15902));
      Log(Op(plane + " disk - boxX0 (face on x=0)", disk, boxX0, 15902));
      Log(Op(plane + " disk & boxX", disk, boxX, 15901));
      Log(Op(plane + " boxX - disk", boxX, disk, 15902));
      Call(sw, "CloseDoc", (string)Call(doc, "GetTitle"));
    }
    Call(sw, "SetUserPreferenceToggle", 477, autoNormal);
    return 0;
  }
}
