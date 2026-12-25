// Iso.cs: writes the disc's ISO 9660 image on Windows, in place of the Linux
// mkisofs the project's build uses (dreamcast/port/build_live.sh):
//     mkisofs -C 0,11702 -V RESIDENT_EVIL_1 -G IP.BIN -joliet -l ...
// - the first 16 sectors are IP.BIN (the Dreamcast's boot sector);
// - every sector number is counted from 11702, where the CDI's data session
//   starts (cdi4dc then places the image there);
// - two name tables: plain ISO names and Joliet ones. The Dreamcast's reader
//   (KallistiOS fs_iso9660.c, init_percd) uses the Joliet table whenever it
//   is there and compares names ignoring case, so Joliet carries the real
//   names; the plain table is written for other readers.
// Rock Ridge (mkisofs -rock) is left out: KallistiOS never reads it on a
// Joliet disc.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

namespace DiscBuilder
{
    public class Iso
    {
        const int S = 2048;
        public int Start = 11702;
        public string Volume = "RESIDENT_EVIL_1";

        class Dir
        {
            public string Name = "";                  // real name ("" = root)
            public Dir Parent;
            public SortedDictionary<string, Dir> Dirs = new(StringComparer.OrdinalIgnoreCase);
            public SortedDictionary<string, Leaf> Files = new(StringComparer.OrdinalIgnoreCase);
            public int Number;                        // path table number (1 = root)
            public long[] Extent = new long[2];       // [0] plain, [1] Joliet
            public int[] Size = new int[2];
            public string[] Iso = new string[2];      // this dir's name in each table
        }

        class Leaf
        {
            public string Name = "";
            public string From = "";
            public long Length;
            public long Extent;
            public string Plain = "";
        }

        readonly Dir root = new() { Name = "" };

        /// Put a file on the disc at PATH ("USA/Data/FOO.TIM"); a later call for
        /// the same path (any case) replaces the earlier one, like an override.
        public void Add(string path, string from)
        {
            var parts = path.Replace('\\', '/').Split('/', StringSplitOptions.RemoveEmptyEntries);
            var d = root;
            for (int i = 0; i < parts.Length - 1; i++)
            {
                if (!d.Dirs.TryGetValue(parts[i], out var next))
                    d.Dirs[parts[i]] = next = new Dir { Name = parts[i], Parent = d };
                d = next;
            }
            string name = parts[^1];
            if (d.Files.TryGetValue(name, out var had)) name = had.Name;   // keep the game's spelling
            d.Files[name] = new Leaf { Name = name, From = from, Length = new FileInfo(from).Length };
        }

        /// Every file under FOLDER, at PREFIX/relative path.
        public void AddTree(string prefix, string folder)
        {
            foreach (var f in Directory.EnumerateFiles(folder, "*", SearchOption.AllDirectories))
                Add(prefix + "/" + Path.GetRelativePath(folder, f).Replace('\\', '/'), f);
        }

        public long TotalBytes => All(root).Sum(f => (f.Length + S - 1) / S * S);

        static IEnumerable<Leaf> All(Dir d) => d.Files.Values.Concat(d.Dirs.Values.SelectMany(All));
        static IEnumerable<Dir> Tree(Dir d) => new[] { d }.Concat(d.Dirs.Values.SelectMany(Tree));

        // ---- names ----

        static string Plain(string name, bool file)
        {
            var sb = new StringBuilder();
            string stem = name, ext = "";
            if (file)
            {
                int dot = name.LastIndexOf('.');
                if (dot > 0) { stem = name[..dot]; ext = name[(dot + 1)..]; }
            }
            string clean(string s) => new string(s.ToUpperInvariant().Select(c => (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ? c : '_').ToArray());
            stem = clean(stem); ext = clean(ext);
            if (stem.Length + ext.Length > 30) stem = stem[..Math.Max(1, 30 - ext.Length)];
            return file ? stem + "." + ext + ";1" : (stem.Length > 31 ? stem[..31] : stem);
        }

        static byte[] Ucs(string s)
        {
            var b = Encoding.BigEndianUnicode.GetBytes(s);
            return b;
        }

        // Each table sorts its own way: ISO 9660 orders by the recorded name's bytes.
        static int Bytes(byte[] a, byte[] b)
        {
            for (int i = 0; i < Math.Min(a.Length, b.Length); i++)
                if (a[i] != b[i]) return a[i] - b[i];
            return a.Length - b.Length;
        }

        void Names()
        {
            foreach (var d in Tree(root))
            {
                var used = new HashSet<string>();
                string unique(string n, bool file)
                {
                    string baseName = n; int k = 1;
                    while (!used.Add(n))
                    {
                        string tag = (k++).ToString();
                        if (file) { int dot = baseName.LastIndexOf('.'); n = baseName[..Math.Max(1, dot - tag.Length)] + tag + baseName[dot..]; }
                        else n = baseName[..Math.Max(1, Math.Min(baseName.Length, 31 - tag.Length))] + tag;
                    }
                    return n;
                }
                foreach (var c in d.Dirs.Values) { c.Iso[0] = unique(Plain(c.Name, false), false); c.Iso[1] = Trim(c.Name, 64); }
                foreach (var f in d.Files.Values) f.Plain = unique(Plain(f.Name, true), true);
            }
        }

        static string Trim(string s, int n) => s.Length > n ? s[..n] : s;

        // A directory's records in table T: (name bytes, is dir, child).
        List<(byte[] id, Dir dir, Leaf file)> Records(Dir d, int t)
        {
            var list = new List<(byte[], Dir, Leaf)>();
            foreach (var c in d.Dirs.Values) list.Add((t == 0 ? Encoding.ASCII.GetBytes(c.Iso[0]) : Ucs(c.Iso[1]), c, null));
            foreach (var f in d.Files.Values) list.Add((t == 0 ? Encoding.ASCII.GetBytes(f.Plain) : Ucs(Trim(f.Name, 62) + ";1"), null, f));
            list.Sort((a, b) => Bytes(a.Item1, b.Item1));
            return list;
        }

        static int RecLen(int idLen) => 33 + idLen + ((idLen & 1) == 0 ? 1 : 0);

        int DirBytes(Dir d, int t)
        {
            int at = RecLen(1) * 2;     // "." and ".."
            foreach (var r in Records(d, t))
            {
                int n = RecLen(r.id.Length);
                if (at % S + n > S) at = (at / S + 1) * S;
                at += n;
            }
            return (at + S - 1) / S * S;
        }

        // Directories in path-table order: by depth, then parent number, then name.
        List<Dir> Ordered(int t)
        {
            var order = new List<Dir> { root };
            for (int i = 0; i < order.Count; i++)
                order.AddRange(Records(order[i], t).Where(r => r.dir != null).Select(r => r.dir));
            // breadth first already gives depth order with parents in number order
            return order;
        }

        byte[] PathTable(List<Dir> order, int t, bool big)
        {
            var ms = new MemoryStream();
            var num = new Dictionary<Dir, int>();
            for (int i = 0; i < order.Count; i++) num[order[i]] = i + 1;
            foreach (var d in order)
            {
                byte[] id = d == root ? new byte[] { 0 } : (t == 0 ? Encoding.ASCII.GetBytes(d.Iso[0]) : Ucs(d.Iso[1]));
                ms.WriteByte((byte)id.Length);
                ms.WriteByte(0);
                uint ext = (uint)(Start + d.Extent[t]);
                ushort parent = (ushort)(d == root ? 1 : num[d.Parent]);
                var e = BitConverter.GetBytes(ext); var p = BitConverter.GetBytes(parent);
                if (big) { Array.Reverse(e); Array.Reverse(p); }
                ms.Write(e); ms.Write(p); ms.Write(id);
                if ((id.Length & 1) == 1) ms.WriteByte(0);
            }
            return ms.ToArray();
        }

        // ---- writing ----

        static void Both32(byte[] b, int at, uint v)
        {
            BitConverter.GetBytes(v).CopyTo(b, at);
            var be = BitConverter.GetBytes(v); Array.Reverse(be); be.CopyTo(b, at + 4);
        }

        static void Both16(byte[] b, int at, ushort v)
        {
            BitConverter.GetBytes(v).CopyTo(b, at);
            var be = BitConverter.GetBytes(v); Array.Reverse(be); be.CopyTo(b, at + 2);
        }

        readonly DateTime when = DateTime.UtcNow;

        void Record(byte[] b, int at, byte[] id, uint extent, uint size, bool dir)
        {
            int n = RecLen(id.Length);
            b[at] = (byte)n;
            Both32(b, at + 2, extent);
            Both32(b, at + 10, size);
            b[at + 18] = (byte)(when.Year - 1900); b[at + 19] = (byte)when.Month; b[at + 20] = (byte)when.Day;
            b[at + 21] = (byte)when.Hour; b[at + 22] = (byte)when.Minute; b[at + 23] = (byte)when.Second; b[at + 24] = 0;
            b[at + 25] = (byte)(dir ? 2 : 0);
            Both16(b, at + 28, 1);
            b[at + 32] = (byte)id.Length;
            id.CopyTo(b, at + 33);
        }

        byte[] DirData(Dir d, int t)
        {
            var b = new byte[d.Size[t]];
            var parent = d.Parent ?? d;
            Record(b, 0, new byte[] { 0 }, (uint)(Start + d.Extent[t]), (uint)d.Size[t], true);
            Record(b, RecLen(1), new byte[] { 1 }, (uint)(Start + parent.Extent[t]), (uint)parent.Size[t], true);
            int at = RecLen(1) * 2;
            foreach (var r in Records(d, t))
            {
                int n = RecLen(r.id.Length);
                if (at % S + n > S) at = (at / S + 1) * S;
                if (r.dir != null) Record(b, at, r.id, (uint)(Start + r.dir.Extent[t]), (uint)r.dir.Size[t], true);
                else Record(b, at, r.id, (uint)(Start + r.file.Extent), (uint)r.file.Length, false);
                at += n;
            }
            return b;
        }

        static void Text(byte[] b, int at, int len, string s, bool ucs)
        {
            if (ucs)
            {
                for (int i = 0; i < len; i += 2) { b[at + i] = 0; b[at + i + 1] = 0x20; }
                var u = Ucs(s); Array.Copy(u, 0, b, at, Math.Min(u.Length, len & ~1));
            }
            else
            {
                for (int i = 0; i < len; i++) b[at + i] = 0x20;
                var a = Encoding.ASCII.GetBytes(s); Array.Copy(a, 0, b, at, Math.Min(a.Length, len));
            }
        }

        void Date17(byte[] b, int at, bool blank)
        {
            var s = blank ? "0000000000000000" : when.ToString("yyyyMMddHHmmss") + "00";
            Encoding.ASCII.GetBytes(s).CopyTo(b, at);
            b[at + 16] = 0;
        }

        byte[] Descriptor(int t, uint volumeSectors, uint ptSize, uint ptL, uint ptM)
        {
            var b = new byte[S];
            b[0] = (byte)(t == 0 ? 1 : 2);
            Encoding.ASCII.GetBytes("CD001").CopyTo(b, 1);
            b[6] = 1;
            Text(b, 8, 32, "", t == 1);
            Text(b, 40, 32, Volume, t == 1);
            Both32(b, 80, volumeSectors);
            if (t == 1) { b[88] = (byte)'%'; b[89] = (byte)'/'; b[90] = (byte)'E'; }
            Both16(b, 120, 1); Both16(b, 124, 1); Both16(b, 128, S);
            Both32(b, 132, ptSize);
            BitConverter.GetBytes(ptL).CopyTo(b, 140);
            var m = BitConverter.GetBytes(ptM); Array.Reverse(m); m.CopyTo(b, 148);
            Record(b, 156, new byte[] { 0 }, (uint)(Start + root.Extent[t]), (uint)root.Size[t], true);
            Text(b, 190, 128, "", t == 1); Text(b, 318, 128, "", t == 1); Text(b, 446, 128, "", t == 1);
            Text(b, 574, 128, "RE1 DISC BUILDER", t == 1);
            Text(b, 702, 37, "", t == 1); Text(b, 739, 37, "", t == 1); Text(b, 776, 37, "", t == 1);
            Date17(b, 813, false); Date17(b, 830, false); Date17(b, 847, true); Date17(b, 864, true);
            b[881] = 1;
            return b;
        }

        /// Write the image. PROGRESS gets 0..1 as the files are copied.
        public void Write(string ipBin, string output, Action<double, string> progress = null)
        {
            Names();
            var order = new[] { Ordered(0), Ordered(1) };
            foreach (var d in Tree(root)) { d.Size[0] = DirBytes(d, 0); d.Size[1] = DirBytes(d, 1); }

            // (genisoimage -C writes the volume size without the session start: checked on our build's ISO)
            // Lay out: 16 system, PVD, SVD, end, path tables, directories, files.
            long at = 19;
            var pt = new byte[2][];
            var ptAt = new long[2, 2];
            for (int t = 0; t < 2; t++)
            {
                // path table sizes don't depend on extents
                int size = PathTable(order[t], t, false).Length;
                int secs = (size + S - 1) / S;
                ptAt[t, 0] = at; at += secs;
                ptAt[t, 1] = at; at += secs;
            }
            for (int t = 0; t < 2; t++)
                foreach (var d in order[t]) { d.Extent[t] = at; at += d.Size[t] / S; }
            foreach (var d in order[0])                       // files in plain-table order
                foreach (var r in Records(d, 0).Where(r => r.file != null))
                {
                    r.file.Extent = at;
                    at += Math.Max(1, (r.file.Length + S - 1) / S);
                }
            long total = at;

            using var o = new FileStream(output, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20);
            var ip = File.ReadAllBytes(ipBin);
            var sys = new byte[16 * S];
            Array.Copy(ip, sys, Math.Min(ip.Length, sys.Length));
            o.Write(sys);
            for (int t = 0; t < 2; t++) pt[t] = PathTable(order[t], t, false);
            o.Write(Descriptor(0, (uint)total, (uint)pt[0].Length, (uint)(Start + ptAt[0, 0]), (uint)(Start + ptAt[0, 1])));
            o.Write(Descriptor(1, (uint)total, (uint)pt[1].Length, (uint)(Start + ptAt[1, 0]), (uint)(Start + ptAt[1, 1])));
            var end = new byte[S]; end[0] = 255; Encoding.ASCII.GetBytes("CD001").CopyTo(end, 1); end[6] = 1;
            o.Write(end);
            for (int t = 0; t < 2; t++)
                foreach (bool big in new[] { false, true })
                {
                    var data = PathTable(order[t], t, big);
                    var padded = new byte[(data.Length + S - 1) / S * S];
                    data.CopyTo(padded, 0);
                    o.Write(padded);
                }
            for (int t = 0; t < 2; t++)
                foreach (var d in order[t])
                {
                    if (o.Position != d.Extent[t] * S) throw new InvalidOperationException("ISO layout slipped at " + d.Name);
                    o.Write(DirData(d, t));
                }
            long done = 0, all = All(root).Sum(f => f.Length);
            var buf = new byte[1 << 20];
            foreach (var d in order[0])
                foreach (var r in Records(d, 0).Where(r => r.file != null))
                {
                    var f = r.file;
                    if (o.Position != f.Extent * S) throw new InvalidOperationException("ISO layout slipped at " + f.Name);
                    long wrote = 0;
                    using (var i = File.OpenRead(f.From))
                    {
                        int n;
                        while ((n = i.Read(buf, 0, buf.Length)) > 0) { o.Write(buf, 0, n); wrote += n; }
                    }
                    if (wrote != f.Length) throw new IOException(f.From + " changed size while being copied");
                    long pad = Math.Max(1, (f.Length + S - 1) / S) * S - f.Length;
                    if (pad > 0) o.Write(new byte[pad]);
                    done += f.Length;
                    progress?.Invoke(all == 0 ? 1 : (double)done / all, f.Name);
                }
            if (o.Position != total * S) throw new InvalidOperationException("ISO size slipped");
        }
    }
}
