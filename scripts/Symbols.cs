// Saca el mapa de funciones de la tabla de simbolos (.symtab) del ELF: CSV Name,Start,End,Size.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

public static class Symbols
{
    public static string Run(string elfPath, string csvOut)
    {
        byte[] e = File.ReadAllBytes(elfPath);
        int sh = BitConverter.ToInt32(e, 0x20), count = BitConverter.ToUInt16(e, 0x30);
        var byAddr = new SortedDictionary<uint, string>();
        for (int i = 1; i < count; i++)
        {
            int h = sh + i * 40;
            if (BitConverter.ToUInt32(e, h + 4) != 2) continue; // SHT_SYMTAB
            int off = BitConverter.ToInt32(e, h + 16), size = BitConverter.ToInt32(e, h + 20);
            int str = BitConverter.ToInt32(e, sh + BitConverter.ToInt32(e, h + 24) * 40 + 16);
            for (int o = off; o < off + size; o += 16)
            {
                if ((e[o + 12] & 15) != 2) continue; // STT_FUNC
                uint addr = BitConverter.ToUInt32(e, o + 4), len = BitConverter.ToUInt32(e, o + 8);
                int n = str + BitConverter.ToInt32(e, o), z = n; while (e[z] != 0) z++;
                string name = Regex.Replace(Encoding.ASCII.GetString(e, n, z - n), "[^A-Za-z0-9_]", "_");
                byAddr[addr] = string.Format("{0},0x{1:X8},0x{2:X8},{3}", name, addr, addr + len, len);
            }
        }
        File.WriteAllLines(csvOut, new[] { "Name,Start,End,Size" }.Concat(byAddr.Values));
        return byAddr.Count + " funciones con nombre";
    }
}