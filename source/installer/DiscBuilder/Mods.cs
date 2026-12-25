// Mods.cs: other people's costumes and weapon fixes, which the player downloads
// and the Disc Builder recognises - nothing of theirs ships with it.
// Each mod is known by the exact files the disc uses (size + MD5), found loose
// in a folder or inside the .zip / .rar / .7z as downloaded. Zip files are read
// directly; the others through Windows' own tar.exe (Windows 11 opens .rar and
// .7z; on Windows 10 the player unpacks them first).
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;

namespace DiscBuilder
{
    public class ModFile
    {
        public string Disc;          // where it goes on the disc, under USA/
        public long Size;
        public string Md5;
    }

    public class Mod
    {
        public string Id, Name, Author, Page, Kind, What;
        public ModFile[] Files;
        // disc path -> where it was found: a file, or "ARCHIVE|entry"
        public Dictionary<string, string> Found = new();
        public bool Have => Files.All(f => Found.ContainsKey(f.Disc));
        public bool Costume => Kind == "Costume";
    }

    public static class Mods
    {
        // The versions on the owner's disc (dreamcast/CREDITS.md), checked against the downloads 3 Dec 2026;
        // pages and authors as shown on Nexus Mods (game domain residentevil1996) that day.
        public static readonly List<Mod> All = new()
        {
            new Mod { Id = "hunk", Name = "HUNK", Author = "SquidKamer", Kind = "Costume", What = "Chris as HUNK",
                Page = "https://www.nexusmods.com/residentevil1996/mods/29",
                Files = new[] { new ModFile { Disc = "Costume/HUNK/CHAR10.EMD", Size = 108252, Md5 = "dcfee315f6cd20eb97e14baa70c04692" } } },
            new Mod { Id = "re3jill", Name = "RE3 Jill Costume", Author = "SquidKamer", Kind = "Costume", What = "Jill in her RE3 outfit",
                Page = "https://www.nexusmods.com/residentevil1996/mods/42",
                Files = new[] { new ModFile { Disc = "Costume/RE3/CHAR11.EMD", Size = 114636, Md5 = "97e4d0c65d5bd71565a4f2b1f65233e5" } } },
            new Mod { Id = "regina", Name = "Regina from Dino Crisis", Author = "SquidKamer", Kind = "Costume", What = "Jill as Regina",
                Page = "https://www.nexusmods.com/residentevil1996/mods/39",
                Files = new[] { new ModFile { Disc = "Costume/REGINA/CHAR11.EMD", Size = 112968, Md5 = "37cadc592d306418fd638549c46d5ad0" } } },
            new Mod { Id = "saturn", Name = "Chris Redfield Saturn Costume Recreation", Author = "JohnRambo787HulkingMenace", Kind = "Costume", What = "Chris in the Saturn outfit (the archived v5.2b file)",
                Page = "https://www.nexusmods.com/residentevil1996/mods/94",
                Files = new[] { new ModFile { Disc = "Costume/SATURN/CHAR10.EMD", Size = 109064, Md5 = "88241618362650e996be57864c1a03e9" } } },
            new Mod { Id = "weaponfix", Name = "PC Exclusive Weapon fix and Improvement", Author = "JohnRambo787HulkingMenace", Kind = "Weapon fix", What = "Proper textures on the MINIMI and Mac 10",
                Page = "https://www.nexusmods.com/residentevil1996/mods/106",
                Files = new[] { new ModFile { Disc = "Players/W08.EMW", Size = 29552, Md5 = "4c6e7878d93220be225d7d50157f2db0" },
                                new ModFile { Disc = "Players/W18.EMW", Size = 27848, Md5 = "b2218fb479ef2b9e02c50a25d747157d" } } },
            new Mod { Id = "shotgun", Name = "Chris Shotgun Texture fix", Author = "LeigiBoy", Kind = "Weapon fix", What = "Chris's shotgun textured properly",
                Page = "https://www.nexusmods.com/residentevil1996/mods/105",
                Files = new[] { new ModFile { Disc = "Players/W03.EMW", Size = 28100, Md5 = "33563a29944a2e15b76e7264338364cc" } } },
        };

        static readonly Dictionary<(long, string), ModFile> byFingerprint =
            All.SelectMany(m => m.Files).ToDictionary(f => (f.Size, f.Md5));
        static readonly HashSet<long> sizes = All.SelectMany(m => m.Files).Select(f => f.Size).ToHashSet();

        public static Mod Of(ModFile f) => All.First(m => m.Files.Contains(f));

        static string Md5(Stream s) => Convert.ToHexString(MD5.HashData(s)).ToLowerInvariant();

        static readonly string[] Archives = { ".zip", ".rar", ".7z" };
        static string Tar => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "tar.exe");

        /// Look through folders and files for mod files; returns (file, location) pairs.
        public static List<(ModFile file, string at)> Scan(IEnumerable<string> paths)
        {
            var found = new List<(ModFile, string)>();
            foreach (var p in paths)
            {
                IEnumerable<string> files;
                if (Directory.Exists(p))
                {
                    try { files = Directory.EnumerateFiles(p, "*", new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true, MaxRecursionDepth = 6 }).ToList(); }
                    catch { continue; }
                }
                else files = new[] { p };
                foreach (var f in files) found.AddRange(Look(f));
            }
            return found;
        }

        static IEnumerable<(ModFile, string)> Look(string path)
        {
            var hits = new List<(ModFile, string)>();
            try
            {
                var info = new FileInfo(path);
                if (!info.Exists) return hits;
                var ext = info.Extension.ToLowerInvariant();
                if (sizes.Contains(info.Length))
                {
                    using var s = info.OpenRead();
                    if (byFingerprint.TryGetValue((info.Length, Md5(s)), out var mf)) hits.Add((mf, path));
                }
                else if (ext == ".zip" && info.Length < 300_000_000)
                {
                    using var zip = ZipFile.OpenRead(path);
                    foreach (var e in zip.Entries.Where(e => sizes.Contains(e.Length)))
                    {
                        using var s = e.Open();
                        if (byFingerprint.TryGetValue((e.Length, Md5(s)), out var mf)) hits.Add((mf, path + "|" + e.FullName));
                    }
                }
                else if ((ext == ".rar" || ext == ".7z") && info.Length < 300_000_000 && File.Exists(Tar))
                {
                    // list first (quick), unpack only the entries of a size some mod file has
                    foreach (var entry in ListTar(path).Where(e => sizes.Contains(e.size)).Select(e => e.name))
                    {
                        var tmp = Path.Combine(Path.GetTempPath(), "RE1 Disc Builder mods", Guid.NewGuid().ToString("N"));
                        Directory.CreateDirectory(tmp);
                        try
                        {
                            var f = Path.Combine(tmp, entry);
                            if (!RunTar(path, tmp, entry) || !File.Exists(f)) continue;
                            var len = new FileInfo(f).Length;
                            using var s = File.OpenRead(f);
                            if (byFingerprint.TryGetValue((len, Md5(s)), out var mf)) hits.Add((mf, path + "|" + entry));
                        }
                        finally { try { Directory.Delete(tmp, true); } catch { } }
                    }
                }
            }
            catch { }
            return hits;
        }

        // "tar -tvf": one line per entry, "-rw-r--r--  0 0      0      108252 Jun 28  2024 Enemy/Char10.EMD"
        static List<(long size, string name)> ListTar(string archive)
        {
            var list = new List<(long, string)>();
            var psi = new ProcessStartInfo(Tar) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true,
                StandardOutputEncoding = System.Text.Encoding.UTF8 };
            psi.ArgumentList.Add("-tvf"); psi.ArgumentList.Add(archive);
            using var p = Process.Start(psi);
            var err = p.StandardError.ReadToEndAsync();
            string line;
            while ((line = p.StandardOutput.ReadLine()) != null)
            {
                if (!line.StartsWith("-")) continue;
                var m = System.Text.RegularExpressions.Regex.Match(line, @"^\S+\s+\S+\s+\S+\s+\S+\s+(\d+)\s+\S+\s+\d+\s+\S+\s(.+)$");
                if (m.Success) list.Add((long.Parse(m.Groups[1].Value), m.Groups[2].Value));
            }
            p.WaitForExit();
            return list;
        }

        static bool RunTar(string archive, string into, string entry = null)
        {
            var psi = new ProcessStartInfo(Tar) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
            psi.ArgumentList.Add("-xf"); psi.ArgumentList.Add(archive); psi.ArgumentList.Add("-C"); psi.ArgumentList.Add(into);
            if (entry != null) psi.ArgumentList.Add(entry);
            using var p = Process.Start(psi);
            p.StandardOutput.ReadToEnd(); p.StandardError.ReadToEnd();
            p.WaitForExit();
            return p.ExitCode == 0;
        }

        /// Copy one found mod file to DEST, checking it is still the right one.
        public static bool Extract(ModFile f, string at, string dest)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(dest));
            var bar = at.IndexOf('|');
            if (bar < 0) File.Copy(at, dest, true);
            else
            {
                string archive = at[..bar], entry = at[(bar + 1)..];
                if (archive.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
                {
                    using var zip = ZipFile.OpenRead(archive);
                    var e = zip.GetEntry(entry) ?? zip.Entries.FirstOrDefault(x => x.FullName == entry);
                    if (e == null) return false;
                    e.ExtractToFile(dest, true);
                }
                else
                {
                    var tmp = Path.Combine(Path.GetTempPath(), "RE1 Disc Builder mods", Guid.NewGuid().ToString("N"));
                    Directory.CreateDirectory(tmp);
                    try
                    {
                        if (!RunTar(archive, tmp, entry) || !File.Exists(Path.Combine(tmp, entry))) return false;
                        File.Copy(Path.Combine(tmp, entry), dest, true);
                    }
                    finally { try { Directory.Delete(tmp, true); } catch { } }
                }
            }
            using var s = File.OpenRead(dest);
            return s.Length == f.Size && Md5(s) == f.Md5;
        }

        /// Is a remembered location still there?
        public static bool StillThere(string at) => File.Exists(at.Split('|')[0]);
    }
}
