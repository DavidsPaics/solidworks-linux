// dimpos.exe: prints the active drawing's sheet size, view outlines and each dimension's value and text position (mm).
// Needs SOLIDWORKS running with a drawing open. Build: csc dimpos.cs   Run: dimpos.exe
using System; using System.Reflection; using System.Runtime.InteropServices;
class P {
  static object Get(object o, string n) { return o.GetType().InvokeMember(n, BindingFlags.GetProperty, null, o, null); }
  static object Call(object o, string n, params object[] a) { return o.GetType().InvokeMember(n, BindingFlags.InvokeMethod, null, o, a); }
  static string Mm(object arr, int i) { return (Convert.ToDouble(((Array)arr).GetValue(i)) * 1000).ToString("0.##"); }
  static void Main() {
    object sw = Marshal.GetActiveObject("SldWorks.Application");
    object d = Get(sw, "ActiveDoc");
    object sh = Call(d, "GetCurrentSheet");
    object p = Call(sh, "GetProperties2");
    Console.WriteLine("sheet " + Mm(p, 5) + " x " + Mm(p, 6) + " mm, scale " + ((Array)p).GetValue(2) + ":" + ((Array)p).GetValue(3));
    for (object v = Call(d, "GetFirstView"); v != null; v = Call(v, "GetNextView")) {
      object o = Call(v, "GetOutline");
      Console.WriteLine(Call(v, "GetName2") + " outline " + Mm(o, 0) + "," + Mm(o, 1) + " - " + Mm(o, 2) + "," + Mm(o, 3) + " mm");
      for (object dd = Call(v, "GetFirstDisplayDimension5"); dd != null; dd = Call(dd, "GetNext5")) {
        object an = Call(dd, "GetAnnotation"); object pos = Call(an, "GetPosition");
        object dm = Call(dd, "GetDimension2", 0);
        Console.WriteLine("  " + Get(dm, "FullName") + " = " + (Convert.ToDouble(Get(dm, "SystemValue")) * 1000) + " mm, text at " + Mm(pos, 0) + ", " + Mm(pos, 1) + " mm");
      }
    }
  }
}
