// simtest.exe : SOLIDWORKS Simulation smoke test through the API, on the active part.
// Creates a static study, applies a library material, fixes one face, adds a normal force on
// another, meshes, runs, and prints the result. The active document must be the 60x40x20 mm block
// made by the test scripts (faces are picked by coordinates).
// Build: csc /r:Microsoft.CSharp.dll simtest.cs
using System; using System.Reflection; using System.Runtime.InteropServices;
class P {
  static void Log(string s) { Console.WriteLine(s); Console.Out.Flush(); }
  // Late binding through IDispatch by name (no type info needed, unlike C# dynamic)
  static object Get(object o, string n) { return o.GetType().InvokeMember(n, BindingFlags.GetProperty, null, o, null); }
  static void Set(object o, string n, object v) { o.GetType().InvokeMember(n, BindingFlags.SetProperty, null, o, new[] { v }); }
  static object Call(object o, string n, params object[] a) { return o.GetType().InvokeMember(n, BindingFlags.InvokeMethod, null, o, a); }
  // call whose LAST argument is an [out] long error code
  static object CallErr(object o, string n, out int err, params object[] a) {
    var args = new object[a.Length + 1]; Array.Copy(a, args, a.Length); args[a.Length] = 0;
    var mod = new ParameterModifier(args.Length); mod[a.Length] = true;
    object r = o.GetType().InvokeMember(n, BindingFlags.InvokeMethod, null, o, args, new[] { mod }, null, null);
    err = Convert.ToInt32(args[a.Length]); return r;
  }
  static readonly object Nothing = new DispatchWrapper(null);   // VBA "Nothing": a null IDispatch
  static int Main() {
    object sw = Marshal.GetActiveObject("SldWorks.Application");
    object doc = Get(sw, "ActiveDoc");
    if (doc == null) { Log("no active document"); return 1; }
    object cwa = Call(sw, "GetAddInObject", "SldWorks.Simulation");
    if (cwa == null) { Log("Simulation add-in not loaded"); return 1; }
    object cw = Get(cwa, "CosmosWorks");
    object cwdoc = Get(cw, "ActiveDoc");
    object sm = Get(cwdoc, "StudyManager");
    int err;
    object st = CallErr(sm, "CreateNewStudy3", out err, "Static 1", 0 /* static */, 0 /* solid mesh */);
    Log("create study: err=" + err + " study=" + (st != null) + " count=" + Get(sm, "StudyCount"));
    if (st == null) return 2;

    object comp = CallErr(Get(st, "SolidManager"), "GetComponentAt", out err, 0);
    object body = CallErr(comp, "GetSolidBodyAt", out err, 0);
    Log("material: " + Call(body, "SetLibraryMaterial", @"C:\Program Files\SOLIDWORKS Corp\SOLIDWORKS\lang\english\sldmaterials\solidworks materials.sldmat", "AISI 1020"));

    // fixed: the back face (z = 0); force: 1000 N normal to the front face (z = 0.02)
    object ext = Get(doc, "Extension"), selm = Get(doc, "SelectionManager");
    Call(doc, "ClearSelection2", true);
    Call(ext, "SelectByID2", "", "FACE", 0.03, 0.02, 0.0, false, 0, Nothing, 0);
    object back = Call(selm, "GetSelectedObject6", 1, -1);
    Call(doc, "ClearSelection2", true);
    Call(ext, "SelectByID2", "", "FACE", 0.03, 0.02, 0.02, false, 0, Nothing, 0);
    object front = Call(selm, "GetSelectedObject6", 1, -1);
    Call(doc, "ClearSelection2", true);
    object lr = Get(st, "LoadsAndRestraintsManager");
    object fix = CallErr(lr, "AddRestraint", out err, 0 /* fixed */, new object[] { back }, Nothing);
    Log("fixture: err=" + err + " " + (fix != null));
    // AddForce3(ForceType, SelectionType, RefDirType, InterpolationMode, DistPercentageOpt, NumOfRows,
    //   DistValue, ForceValue, NonUniformLoading, NULoadingOnBeam, NonUniformLoadDistDef, NonUniformLoadDistType,
    //   Ucode, TorqueNFVal, Comps, FlipOrigin, IsCurvedBeam, DispArray, RefGeom, PerUnitLength, out ErrorCode):
    // a normal force takes its magnitude in TorqueNFVal and the faces in DispArray
    object force = null;
    Log("  front face found: " + (front != null) + ", back face found: " + (back != null));
    object[] compsShapes = { Nothing, new object[0], null };
    foreach (var comps in compsShapes) {
      force = CallErr(lr, "AddForce3", out err, 1 /* swsForceTypeNormal */, 0, 0, 0, 0, 0, new double[] { 0 },
                      new double[] { 0, 0, 0, 0, 0, 0 }, false, false, 0, 0, 0 /* SI */, 1000.0, comps, false, false,
                      new object[] { front }, Nothing, false);
      Log("  AddForce3 comps=" + Array.IndexOf(compsShapes, comps) + ": err=" + err);
      if (force != null) break;
    }
    Log("force: err=" + err + " " + (force != null));

    object mesh = Get(st, "Mesh");
    int me = Convert.ToInt32(Call(st, "CreateMesh", 0 /* mm */, 4.0, 0.2));
    Log("mesh: err=" + me + " nodes=" + Get(mesh, "NodeCount") + " elements=" + Get(mesh, "ElementCount"));
    if (me != 0) return 3;

    int re = Convert.ToInt32(Call(st, "RunAnalysis"));
    Log("run: err=" + re);
    if (re != 0) return 4;
    object res = Get(st, "Results");
    object[] stress = (object[])CallErr(res, "GetMinMaxStress", out err, 9 /* von Mises */, 0, 1, Nothing, 3 /* MPa */);
    Log("von Mises min/max (MPa): " + string.Join(" ", Array.ConvertAll(stress, o => o.ToString())) + " err=" + err);
    return 0;
  }
}
