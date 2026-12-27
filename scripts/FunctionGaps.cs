// Completa el mapa de funciones de Ghidra:
//  1. recorre las zonas de .text que ninguna funcion cubre y las parte en funciones
//     (fin = "jr $ra" + hueco de retardo, si ningun salto previo pasa de ahi);
//  2. anade los inicios a los que solo se llega por punteros guardados en datos (vtables de C++).
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;

public static class FunctionGaps
{
    const uint JrRa = 0x03E00008;
    static byte[] elf;
    static uint textAddr, textOff, textEnd;

    static uint Word(uint a) { return BitConverter.ToUInt32(elf, (int)(textOff + a - textAddr)); }
    static uint Hex(string s) { return uint.Parse(s.Trim('"').Substring(2), NumberStyles.HexNumber); }

    // Destino de un salto relativo condicional, o 0 si no lo es.
    static uint BranchTarget(uint pc, uint w)
    {
        uint op = w >> 26, rt = (w >> 16) & 31, rs = (w >> 21) & 31;
        bool branch = (op >= 4 && op <= 7) || (op >= 20 && op <= 23) || (op == 1 && (rt & 0x0C) == 0)
                      || (op == 1 && rt >= 16 && rt <= 19) || ((op == 17 || op == 18) && rs == 8);
        return branch ? (uint)(pc + 4 + ((short)(w & 0xFFFF) << 2)) : 0;
    }

    static bool IsJump(uint a)
    {
        uint w = Word(a), op = w >> 26, fn = w & 63;
        return op == 2 || op == 3 || (op == 0 && (fn == 8 || fn == 9)) || BranchTarget(a, w) != 0;
    }

    public static string Run(string csvIn, string elfPath, string csvOut)
    {
        elf = File.ReadAllBytes(elfPath);
        uint sh = BitConverter.ToUInt32(elf, 0x20); int count = BitConverter.ToUInt16(elf, 0x30);
        uint strOff = BitConverter.ToUInt32(elf, (int)sh + BitConverter.ToUInt16(elf, 0x32) * 40 + 16);
        var data = new List<uint[]>();
        for (int i = 1; i < count; i++)
        {
            int h = (int)sh + i * 40, n = (int)(strOff + BitConverter.ToUInt32(elf, h)), e = n;
            while (elf[e] != 0) e++;
            string name = System.Text.Encoding.ASCII.GetString(elf, n, e - n);
            uint addr = BitConverter.ToUInt32(elf, h + 12), off = BitConverter.ToUInt32(elf, h + 16), size = BitConverter.ToUInt32(elf, h + 20);
            if (name == ".text") { textAddr = addr; textOff = off; textEnd = addr + size; }
            if (name == ".data" || name == ".rodata" || name == ".ctors" || name == ".dtors") data.Add(new[] { addr, off, size });
        }

        var lines = File.ReadAllLines(csvIn).ToList();
        var starts = new HashSet<uint>(); var covered = new uint[(textEnd - textAddr) / 4]; // guarda el fin de la funcion
        foreach (var l in lines.Skip(1))
        {
            var p = l.Split(','); uint s = Hex(p[1]), e = Hex(p[2]); starts.Add(s);
            for (uint a = Math.Max(s, textAddr); a < e && a < textEnd; a += 4) covered[(a - textAddr) / 4] = Math.Max(covered[(a - textAddr) / 4], e);
        }

        var pointers = new HashSet<uint>();
        foreach (var d in data)
            for (uint o = 0; o + 4 <= d[2]; o += 4)
            {
                uint v = BitConverter.ToUInt32(elf, (int)(d[1] + o));
                if (v >= textAddr && v < textEnd && (v & 3) == 0) pointers.Add(v);
            }

        int fromGaps = 0, fromPointers = 0;
        Action<uint, uint> add = (s, e) =>
        {
            starts.Add(s);
            lines.Add(string.Format("FUN_{0:x8},0x{0:X8},0x{1:X8},{2}", s, e, e - s));
        };

        for (uint a = textAddr; a < textEnd;)
        {
            if (covered[(a - textAddr) / 4] != 0 || Word(a) == 0) { a += 4; continue; }
            // Ghidra puede dejar fuera el hueco de retardo del ultimo salto: es cola de la funcion anterior.
            if (a > textAddr && covered[(a - 4 - textAddr) / 4] != 0 && IsJump(a - 4)) { a += 4; continue; }
            uint s = a, far = a, end = 0;
            for (uint x = a; x < textEnd && covered[(x - textAddr) / 4] == 0; x += 4)
            {
                end = x + 4;
                uint w = Word(x), t = BranchTarget(x, w);
                if (t > far && t < s + 0x20000) far = t;
                bool stop = w == JrRa || (w >> 26) == 2 || (w & 0xFC1FFFFF) == 0x00000008; // jr $ra, j, jr reg
                if (stop && x + 4 >= far && x + 8 <= textEnd && covered[(x + 4 - textAddr) / 4] == 0) { end = x + 8; break; }
            }
            for (uint x = s; x < end && x < textEnd; x += 4) if (covered[(x - textAddr) / 4] == 0) covered[(x - textAddr) / 4] = end;
            if (!starts.Contains(s)) { add(s, end); fromGaps++; }
            a = end;
        }

        foreach (uint v in pointers.OrderBy(q => q))
        {
            if (starts.Contains(v) || v < textAddr + 12) continue;
            bool afterReturn = Word(v - 8) == JrRa || (Word(v - 4) == 0 && Word(v - 12) == JrRa);
            uint end = covered[(v - textAddr) / 4];
            if (afterReturn && end > v && Word(v) != 0) { add(v, end); fromPointers++; }
        }

        File.WriteAllLines(csvOut, lines);
        return string.Format("funciones recuperadas: {0} en zonas sin analizar, {1} por punteros", fromGaps, fromPointers);
    }
}
