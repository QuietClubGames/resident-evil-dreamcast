// Recognising a game from what is inside its files, not from their names: the publisher's ID that
// every disc carries (PlayStation: the program's name in the root folder, e.g. SLUS_005.51; Saturn and
// Dreamcast: the header at the start of the data, e.g. T-1221H; DS: the four-letter game code at 0x0C).
// The versions below were read from the owner's own copies on 3 Dec 2026.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace DiscBuilder
{
    // What a file turned out to be. Slot: which game line it fills (null: not one of ours).
    // Ok: the right version. Label: the version in words. Problem: why it can't be used.
    class Found
    {
        public string Slot, Label, Problem, Path; public bool Ok => Problem == null;
    }

    // The versions the Disc Builder takes, for the "Which versions do I need?" panel and the checks.
    class Wanted
    {
        public string Slot, Game, Version, Id, Formats;
        public static readonly Wanted[] All = {
            new Wanted { Slot = "gog", Game = "Resident Evil (PC)", Version = "The GOG release, installed in English", Id = "its USA folder", Formats = "The folder itself (it holds Stage1, Sound, Data...)" },
            new Wanted { Slot = "dc", Game = "Resident Evil: Director's Cut (PlayStation)", Version = "USA", Id = "SLUS-00551", Formats = ".bin with .cue, or .iso" },
            new Wanted { Slot = "ds", Game = "Resident Evil: Deadly Silence (Nintendo DS)", Version = "USA", Id = "game code ABHE", Formats = ".nds" },
            new Wanted { Slot = "sat", Game = "Resident Evil (Sega Saturn)", Version = "USA, version 1.002", Id = "T-1221H", Formats = ".bin with .cue" },
            new Wanted { Slot = "bio", Game = "Bio Hazard (PlayStation, Japan)", Version = "Japan, 1.0 or 1.1", Id = "SLPS-00222", Formats = ".bin with .cue, or .iso" },
            new Wanted { Slot = "re2a", Game = "Resident Evil 2 (Dreamcast), disc 1", Version = "USA", Id = "disc 1 of 2 (tested with RDC-110)", Formats = ".gdi or .cdi" },
            new Wanted { Slot = "re2b", Game = "Resident Evil 2 (Dreamcast), disc 2", Version = "USA", Id = "disc 2 of 2", Formats = ".gdi or .cdi" },
            new Wanted { Slot = "re3", Game = "Resident Evil 3: Nemesis (Dreamcast)", Version = "USA, version 1.000", Id = "T1220N", Formats = ".gdi or .cdi" },
            new Wanted { Slot = "proto", Game = "Bio Hazard prototype (PlayStation)", Version = "The sample dated 4 August 1995", Id = "PSX.EXE, 1995-08-04", Formats = ".bin or .iso" },
            new Wanted { Slot = "trial", Game = "Bio Hazard trial edition (PlayStation)", Version = "Japan, January 1996", Id = "SLPM-80027", Formats = ".bin or .iso" },
        };
    }

    static class Identify
    {
        // Every file and folder under `root` that is one of the games (or looks like one but is the
        // wrong version). `progress` is told how many files have been looked at.
        public static List<Found> Scan(string root, Action<int> progress = null)
        {
            var found = new List<Found>();
            var skip = new HashSet<string>(StringComparer.OrdinalIgnoreCase);   // track files a .cue / .gdi already stands for
            int seen = 0;
            var dirs = new Stack<string>(); dirs.Push(root);
            while (dirs.Count > 0)
            {
                var dir = dirs.Pop();
                string[] files, subs;
                try { files = Directory.GetFiles(dir); subs = Directory.GetDirectories(dir); } catch { continue; }
                if (IsGogFolder(dir)) { found.Add(new Found { Slot = "gog", Label = PcLabel(dir), Path = dir }); continue; }
                foreach (var f in files.Where(f => Ext(f) == ".cue" || Ext(f) == ".gdi"))
                    foreach (var t in TracksOf(f)) skip.Add(t);
                foreach (var f in files.OrderBy(f => Ext(f) == ".cue" || Ext(f) == ".gdi" ? 0 : 1))
                {
                    if (skip.Contains(f)) continue;
                    var r = File(f);
                    seen++; progress?.Invoke(seen);
                    if (r != null) found.Add(r);
                }
                foreach (var s in subs)
                {
                    var name = System.IO.Path.GetFileName(s);
                    if (name.StartsWith("$") || name.Equals("Windows", StringComparison.OrdinalIgnoreCase) || name.Equals("node_modules", StringComparison.OrdinalIgnoreCase)) continue;
                    dirs.Push(s);
                }
            }
            return found;
        }

        // The PC game's data folder: Stage1-7, Sound, Voice, and the PC's own Objspr and Effspr folders
        // (an extracted PlayStation disc has the stages too, but not those two, and has a STAGE8).
        public static bool IsGogFolder(string dir)
        {
            bool Has(string n) => Directory.Exists(System.IO.Path.Combine(dir, n));
            return Has("Stage1") && Has("Stage7") && Has("Sound") && Has("Voice") && Has("Objspr") && Has("Effspr") && !Has("Stage8");
        }
        // The label for a PC game folder: the GOG release when its install folder holds GOG's files.
        static string PcLabel(string dir)
        {
            var up = System.IO.Path.GetDirectoryName(dir);
            bool gog = up != null && Directory.GetFiles(up, "goggame-*.info").Length > 0;
            return gog ? "GOG release" : "PC release";
        }

        static string Ext(string f) => System.IO.Path.GetExtension(f).ToLowerInvariant();

        // One file (or a game folder): what it is, or null when it is none of ours.
        public static Found File(string path)
        {
            try
            {
                if (Directory.Exists(path))
                {
                    if (IsGogFolder(path)) return new Found { Slot = "gog", Label = PcLabel(path), Path = path };
                    var usa = System.IO.Path.Combine(path, "USA");             // the install folder picked instead of its USA folder
                    return IsGogFolder(usa) ? new Found { Slot = "gog", Label = PcLabel(usa), Path = usa } : null;
                }
                switch (Ext(path))
                {
                    case ".nds": return Ds(path);
                    case ".cue": { var t = TracksOf(path).FirstOrDefault(); var r = t != null ? Disc(t) : null; if (r != null) r.Path = path; return r; }
                    case ".gdi": { var t = TracksOf(path).Skip(2).FirstOrDefault(); var r = t != null ? Dreamcast(t) : null; if (r != null) r.Path = path; return r; }
                    case ".cdi": return Dreamcast(path);
                    case ".bin": case ".iso": case ".img": return new FileInfo(path).Length > 1 << 20 ? Disc(path) : null;
                    default: return null;
                }
            }
            catch { return null; }
        }

        // The tracks a .cue or .gdi names, in order, as full paths.
        static List<string> TracksOf(string sheet)
        {
            var dir = System.IO.Path.GetDirectoryName(sheet);
            var list = new List<string>();
            try
            {
                foreach (var line in System.IO.File.ReadAllLines(sheet))
                {
                    var m = Ext(sheet) == ".cue" ? Regex.Match(line, "FILE\\s+\"(.+?)\"", RegexOptions.IgnoreCase)
                                                 : Regex.Match(line.Trim(), "^\\d+\\s+\\d+\\s+\\d+\\s+\\d+\\s+(\"[^\"]+\"|\\S+)");
                    if (m.Success) list.Add(System.IO.Path.Combine(dir, m.Groups[1].Value.Trim('"')));
                }
            }
            catch { }
            return list;
        }

        static Found Ds(string path)
        {
            var h = Read(path, 0, 0x20);
            if (h == null || h.Length < 0x20) return null;
            string title = Encoding.ASCII.GetString(h, 0, 12).TrimEnd('\0'), code = Encoding.ASCII.GetString(h, 12, 4);
            if (!title.StartsWith("RESIDENTEVIL") && !title.StartsWith("BIOHAZARD")) return null;
            if (code == "ABHE") return new Found { Slot = "ds", Label = "USA (ABHE)", Path = path };
            string region = code.EndsWith("P") ? "European" : code.EndsWith("J") ? "Japanese" : "a different";
            return new Found { Slot = "ds", Label = code, Problem = $"This is {region} Deadly Silence ({code}). The American one (ABHE) is needed.", Path = path };
        }

        // A CD image: PlayStation (ISO 9660 with the program's name in the root) or Saturn (its header).
        static Found Disc(string path)
        {
            var first = Read(path, 0, 2352);
            if (first == null) return null;
            bool raw = first.Length >= 16 && first[0] == 0 && first.Skip(1).Take(10).All(b => b == 0xFF) && first[11] == 0;
            byte[] user = raw ? first.Skip(16).Take(256).ToArray() : first.Take(256).ToArray();
            if (Encoding.ASCII.GetString(user, 0, 15) == "SEGA SEGASATURN")
            {
                string product = Encoding.ASCII.GetString(user, 0x20, 10).Trim(), title = Encoding.ASCII.GetString(user, 0x60, 32).Trim();
                if (!title.StartsWith("RESIDENT EVIL") && !title.StartsWith("BIOHAZARD")) return null;
                if (product == "T-1221H") return new Found { Slot = "sat", Label = "USA (T-1221H)", Path = path };
                return new Found { Slot = "sat", Label = product, Problem = $"This Saturn disc is {product}. The American one (T-1221H) is needed.", Path = path };
            }
            var (exe, date) = PsRoot(path, raw);
            if (exe == null) return null;
            switch (exe)
            {
                case "SLUS_005.51": return new Found { Slot = "dc", Label = "USA (SLUS-00551)", Path = path };
                case "SLPM_800.27": return new Found { Slot = "trial", Label = "Japan, Jan 1996 (SLPM-80027)", Path = path };
                case "PSX.EXE": return date == "19950804" ? new Found { Slot = "proto", Label = "Sample, 4 Aug 1995", Path = path } : null;
                case "SLUS_001.70": return new Found { Slot = "dc", Label = "SLUS-00170", Problem = "This is the original PlayStation release, not the Director's Cut (SLUS-00551).", Path = path };
                case "SLPS_002.22": return new Found { Slot = "bio", Label = "Japan (SLPS-00222)", Path = path };
            }
            if (Regex.IsMatch(exe, "^SLES_00[59]\\d\\d") || exe.StartsWith("SLPS_") || exe.StartsWith("SLES_"))
                return null;                                    // some other game - left alone
            return null;
        }

        // The PlayStation disc's program name in its root folder, and the volume's creation date.
        static (string, string) PsRoot(string path, bool raw)
        {
            byte[] Sector(long n) { var d = Read(path, n * (raw ? 2352 : 2048), raw ? 2352 : 2048); if (d == null) return null; return raw ? d.Skip(d[15] == 2 ? 24 : 16).Take(2048).ToArray() : d; }
            var pvd = Sector(16);
            if (pvd == null || Encoding.ASCII.GetString(pvd, 1, 5) != "CD001") return (null, null);
            string date = Encoding.ASCII.GetString(pvd, 813, 8);
            uint ext = BitConverter.ToUInt32(pvd, 156 + 2), len = BitConverter.ToUInt32(pvd, 156 + 10);
            for (uint s = 0; s < (len + 2047) / 2048 && s < 8; s++)
            {
                var d = Sector(ext + s); if (d == null) break;
                for (int i = 0; i < d.Length && d[i] != 0; i += d[i])
                {
                    var name = Encoding.ASCII.GetString(d, i + 33, d[i + 32]).Split(';')[0];
                    if (Regex.IsMatch(name, "^S[LC][A-Z]{2}_\\d{3}\\.\\d{2}$") || name == "PSX.EXE") return (name, date);
                }
            }
            return (null, date);
        }

        // A Dreamcast image: its IP.BIN header, at the start of a .gdi's data track or somewhere in a
        // .cdi (a .cdi keeps its data session after the audio, so it is searched for).
        static Found Dreamcast(string path)
        {
            byte[] sig = Encoding.ASCII.GetBytes("SEGA SEGAKATANA ");
            long size = new FileInfo(path).Length; const int chunk = 32 << 20;
            using (var f = System.IO.File.OpenRead(path))
            {
                var buf = new byte[chunk + 512];
                foreach (long at in new long[] { 0, Math.Max(0, size / 2 - chunk), Math.Max(0, size - chunk) }.Distinct())
                {
                    f.Seek(at, SeekOrigin.Begin); int n = f.Read(buf, 0, buf.Length);
                    int i = IndexOf(buf, n, sig);
                    if (i < 0 || i + 0x100 > n) continue;
                    string device = Encoding.ASCII.GetString(buf, i + 0x20, 16), product = Encoding.ASCII.GetString(buf, i + 0x40, 10).Trim(),
                           version = Encoding.ASCII.GetString(buf, i + 0x4A, 6).Trim(), title = Encoding.ASCII.GetString(buf, i + 0x80, 32).Trim();
                    var disc = Regex.Match(device, "GD-ROM(\\d)/(\\d)");
                    if (title.StartsWith("RESIDENT EVIL 2") || title.StartsWith("BIOHAZARD 2"))
                    {
                        string slot = disc.Success && disc.Groups[1].Value == "2" ? "re2b" : "re2a";
                        string which = slot == "re2a" ? "disc 1" : "disc 2";
                        if (title.StartsWith("BIOHAZARD")) return new Found { Slot = slot, Label = product, Problem = "This is the Japanese Biohazard 2. The American Resident Evil 2 is needed.", Path = path };
                        return new Found { Slot = slot, Label = $"USA, {which} ({product}, {version})", Path = path };
                    }
                    if (title.StartsWith("RESIDENT EVIL3") || title.StartsWith("RESIDENT EVIL 3") || title.StartsWith("BIOHAZARD3") || title.StartsWith("BIOHAZARD 3"))
                    {
                        if (product == "T1220N") return new Found { Slot = "re3", Label = $"USA ({product}, {version})", Path = path };
                        return new Found { Slot = "re3", Label = product, Problem = $"This Resident Evil 3 is {product}. The American one (T1220N) is needed.", Path = path };
                    }
                    return null;
                }
            }
            return null;
        }

        static int IndexOf(byte[] hay, int n, byte[] needle)
        {
            for (int i = 0; i <= n - needle.Length; i++)
            {
                if (hay[i] != needle[0]) continue;
                int k = 1; while (k < needle.Length && hay[i + k] == needle[k]) k++;
                if (k == needle.Length) return i;
            }
            return -1;
        }

        static byte[] Read(string path, long at, int count)
        {
            try
            {
                using (var f = System.IO.File.OpenRead(path))
                {
                    if (at + count > f.Length) count = (int)Math.Max(0, f.Length - at);
                    if (count <= 0) return null;
                    f.Seek(at, SeekOrigin.Begin); var b = new byte[count]; int got = 0;
                    while (got < count) { int r = f.Read(b, got, count - got); if (r <= 0) break; got += r; }
                    return b;
                }
            }
            catch { return null; }
        }
    }
}
