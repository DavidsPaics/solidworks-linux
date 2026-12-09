// apisig.exe <interop dll> <regex> : print enum values and interface methods whose "Interface.Method" matches the regex,
// with parameter names and types. Used to check SOLIDWORKS API signatures for test scripts.
using System; using System.Linq; using System.Reflection; using System.Text.RegularExpressions;
class P { static void Main(string[] a) {
  var asm = Assembly.LoadFrom(a[0]); var re = new Regex(a[1]);
  foreach (var t in asm.GetTypes().Where(t => t.IsEnum))   // enums: "Enum.Member = value"
    foreach (var n in Enum.GetNames(t))
      if (re.IsMatch(t.Name + "." + n)) Console.WriteLine(t.Name + "." + n + " = " + Convert.ToInt64(Enum.Parse(t, n)));
  foreach (var t in asm.GetTypes().Where(t => t.IsEnum))
    foreach (var f in t.GetFields(BindingFlags.Public | BindingFlags.Static))
      if (re.IsMatch(t.Name + "." + f.Name)) Console.WriteLine(t.Name + "." + f.Name + " = " + Convert.ToInt64(f.GetValue(null)));
  foreach (var t in asm.GetTypes().Where(t => t.IsInterface))
    foreach (var m in t.GetMethods()) {
      var n = t.Name + "." + m.Name; if (!re.IsMatch(n)) continue;
      Console.WriteLine(m.ReturnType.Name + " " + n + "(" + string.Join(", ", m.GetParameters().Select(p => p.ParameterType.Name + " " + p.Name)) + ")");
    } } }
