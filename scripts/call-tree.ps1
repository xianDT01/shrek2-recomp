# Arbol de llamadas de un fotograma, con nombres.  .\call-tree.ps1 tmp\calls.txt -Depth 6 -Under DrawAll
# El fichero lo escribe el juego con PS2X_CALL_FRAME=<fichero>,<numero de fotograma>.
param([Parameter(Mandatory)][string]$File, [int]$Depth = 5, [string]$Under = '', [int]$Max = 400)
$Root = Split-Path $PSScriptRoot -Parent
Add-Type -TypeDefinition @'
using System; using System.IO; using System.Linq; using System.Collections.Generic; using System.Globalization;
public static class CallTree {
  class Node { public string name; public string args = "", ret = ""; public int count = 1; public List<Node> kids = new List<Node>(); }
  static string Short(string n) { int i = n.IndexOf("__", 1); if (i < 0) return n; return n.Substring(0, i) + " (" + n.Substring(i + 2) + ")"; }
  static string Key(Node n) { return n.name + "|" + string.Join(",", n.kids.Select(k => Key(k)).ToArray()); }
  static void Print(Node n, int d, int depth, List<string> o) {
    if (d > depth) return;
    o.Add(new string(' ', d * 2) + n.name + (n.count > 1 ? "  x" + n.count : "") + "  " + n.args + " => " + n.ret);
    Node last = null; string lastKey = null; var packed = new List<Node>();
    foreach (var k in n.kids) { var key = Key(k); if (last != null && key == lastKey) { last.count++; continue; } packed.Add(k); last = k; lastKey = key; }
    foreach (var k in packed) Print(k, d + 1, depth, o);
  }
  static void Find(Node n, string under, List<Node> f) { if (n.name.StartsWith(under)) { f.Add(n); return; } foreach (var k in n.kids) Find(k, under, f); }
  public static List<string> Run(string sym, string file, int depth, string under) {
    var names = new Dictionary<uint, string>();
    foreach (var l in File.ReadLines(sym)) { var s = l.Split(' '); if (s.Length < 5 || s[2] != "2") continue; names[uint.Parse(s[0], NumberStyles.HexNumber)] = Short(s[4]); }
    // La pila del juego (sp) dice quien llama a quien, aunque el hilo se haya parado y seguido a mitad de una funcion.
    var root = new Node { name = "(fotograma)" }; var st = new Stack<Node>(); st.Push(root); var to = new Stack<uint>(); to.Push(uint.MaxValue);
    foreach (var l in File.ReadLines(file)) {
      var s = l.Split(' '); if (s.Length < 4) continue;
      uint sp = uint.Parse(s[s[0] == "C" ? 2 : 1], NumberStyles.HexNumber);
      while (to.Peek() < sp) { to.Pop(); st.Pop(); }
      if (to.Peek() == sp) { var done = st.Pop(); to.Pop(); if (s[0] == "R") done.ret = s[2] + " " + s[3]; }
      if (s[0] != "C") continue;
      uint t = uint.Parse(s[1], NumberStyles.HexNumber); string n; if (!names.TryGetValue(t, out n)) n = "func_" + s[1];
      var k = new Node { name = n, args = string.Join(" ", s.Skip(3).ToArray()) }; st.Peek().kids.Add(k); st.Push(k); to.Push(sp);
    }
    var o = new List<string>(); var f = new List<Node>(); if (under == "") f.Add(root); else Find(root, under, f);
    foreach (var n in f) Print(n, 0, depth, o);
    return o;
  }
}
'@
[CallTree]::Run("$Root\analysis\symbols.txt", (Resolve-Path $File), $Depth, $Under) | Select-Object -First $Max
