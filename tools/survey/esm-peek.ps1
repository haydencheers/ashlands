# Clean-room observation tool: prints the subrecords of selected records with hex, and the
# bytes interpreted as int32 / float32 groups, so field meanings can be inferred and documented.
param(
  [Parameter(Mandatory)][string]$File,
  [Parameter(Mandatory)][string]$Type,
  [string]$Name = "",        # match NAME subrecord (exact, case-insensitive); empty = any
  [int]$Skip = 0,
  [int]$Take = 1,
  [int]$MaxBytes = 64
)
$src = @'
using System; using System.IO; using System.Text; using System.Collections.Generic;
public static class Peek {
  static string Hex(byte[] d, int o, int n) { var sb = new StringBuilder(); for (int i = 0; i < n; i++) sb.Append(d[o + i].ToString("x2")).Append(i % 4 == 3 ? "  " : " "); return sb.ToString(); }
  static string Asc(byte[] d, int o, int n) { var sb = new StringBuilder(); for (int i = 0; i < n; i++) { byte b = d[o + i]; sb.Append(b >= 32 && b < 127 ? (char)b : '.'); } return sb.ToString(); }
  public static string Run(string file, string type, string name, int skip, int take, int maxBytes) {
    var d = File.ReadAllBytes(file); int p = 0, hit = 0; var sb = new StringBuilder();
    while (p + 16 <= d.Length && take > 0) {
      string tag = Encoding.ASCII.GetString(d, p, 4); int size = BitConverter.ToInt32(d, p + 4);
      if (tag == type) {
        bool match = name.Length == 0;
        if (!match) {
          int q = p + 16; while (q < p + 16 + size) { string st = Encoding.ASCII.GetString(d, q, 4); int ss = BitConverter.ToInt32(d, q + 4);
            if (st == "NAME" && string.Equals(Encoding.GetEncoding(1252).GetString(d, q + 8, ss).TrimEnd('\0'), name, StringComparison.OrdinalIgnoreCase)) { match = true; break; } q += 8 + ss; }
        }
        if (match && hit++ >= skip) {
          take--; sb.AppendLine(string.Format("=== {0} @0x{1:x} size={2} flags=0x{3:x}", tag, p, size, BitConverter.ToUInt32(d, p + 12)));
          int q = p + 16;
          while (q < p + 16 + size) {
            string st = Encoding.ASCII.GetString(d, q, 4); int ss = BitConverter.ToInt32(d, q + 4); int n = Math.Min(ss, maxBytes);
            sb.Append(string.Format("  {0} [{1,5}] ", st, ss)).Append(Asc(d, q + 8, n)).AppendLine();
            sb.Append("               hex: ").AppendLine(Hex(d, q + 8, n));
            if (ss % 4 == 0 && ss <= 64) {
              var ints = new List<string>(); var fl = new List<string>();
              for (int i = 0; i < ss; i += 4) { ints.Add(BitConverter.ToInt32(d, q + 8 + i).ToString()); fl.Add(BitConverter.ToSingle(d, q + 8 + i).ToString("G6")); }
              sb.AppendLine("               i32: " + string.Join(" ", ints)); sb.AppendLine("               f32: " + string.Join(" ", fl));
            }
            q += 8 + ss;
          }
        }
      }
      p += 16 + size;
    }
    return sb.ToString();
  }
}
'@
Add-Type -TypeDefinition $src
[Peek]::Run($File, $Type, $Name, $Skip, $Take, $MaxBytes)
