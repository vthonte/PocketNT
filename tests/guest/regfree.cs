// The class for .NET that a manifest names in regfree.cpp.
using System.Runtime.InteropServices;

[assembly: System.Reflection.AssemblyVersion("1.0.0.0")]

namespace PocketNT {
    [ComVisible(true), Guid("5F0B2D9A-0005-4C1B-9E57-706F636B6E74")]
    public class Managed {
        public int Answer() { return 42; }
    }
}
