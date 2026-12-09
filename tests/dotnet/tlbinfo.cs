// tlbinfo.exe <file.tlb|dll>            : list the coclasses (name, CLSID) in a type library
// tlbinfo.exe /register <file.tlb|dll>  : register the type library (Wine has no regtlib.exe)
using System; using System.Runtime.InteropServices; using System.Runtime.InteropServices.ComTypes;
class P {
  [DllImport("oleaut32.dll", CharSet = CharSet.Unicode, PreserveSig = false)]
  static extern void LoadTypeLibEx(string file, int regkind, out ITypeLib tl);
  static int Main(string[] a) {
    ITypeLib tl;
    if (a[0] == "/register") {
      try { LoadTypeLibEx(a[1], 1 /* REGKIND_REGISTER */, out tl); return 0; }
      catch (Exception e) { Console.Error.WriteLine(e.Message); return 1; }
    }
    LoadTypeLibEx(a[0], 2 /* REGKIND_NONE */, out tl);
    for (int i = 0; i < tl.GetTypeInfoCount(); i++) {
      System.Runtime.InteropServices.ComTypes.TYPEKIND k; tl.GetTypeInfoType(i, out k);
      if (k != System.Runtime.InteropServices.ComTypes.TYPEKIND.TKIND_COCLASS) continue;
      ITypeInfo ti; tl.GetTypeInfo(i, out ti);
      string name, doc, help; int ctx; ti.GetDocumentation(-1, out name, out doc, out ctx, out help);
      IntPtr pa; ti.GetTypeAttr(out pa);
      var ta = (System.Runtime.InteropServices.ComTypes.TYPEATTR)Marshal.PtrToStructure(pa, typeof(System.Runtime.InteropServices.ComTypes.TYPEATTR));
      Console.WriteLine("{" + ta.guid.ToString().ToUpper() + "}  " + name + (string.IsNullOrEmpty(doc) ? "" : "  (" + doc + ")"));
      ti.ReleaseTypeAttr(pa);
    }
    return 0; } }
