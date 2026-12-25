// Builder.cs: what the Build button does (step 5 of 7).
//   1. recipe.py (run by the bundled Python) makes every added file from the
//      user's games into a work folder, the way dreamcast/overrides/USA is
//      made on the owner's computer (installer/RECIPE.md);
//   2. Iso writes the disc: the game program, the PC game's folders, and the
//      work folder laid over them (as dreamcast/port/build_live.sh does);
//   3. cdi4dc turns it into the CDI.
// Progress comes back as lines from recipe.py: "STEP i n text", "DONE", or
// "FAIL text"; everything it prints also goes to the log beside the work folder.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Threading;

namespace DiscBuilder
{
    public class Builder
    {
        // Where the helper files are (python, recipe.py, bin, game, ours, repo). Normally beside the program.
        // The one-file program carries them inside itself (payload.zip) and unpacks them once to Home/program.
        static readonly Lazy<string> app = new Lazy<string>(FindApp);
        public static string App => app.Value;
        static string FindApp()
        {
            var here = AppContext.BaseDirectory;
            if (File.Exists(Path.Combine(here, "recipe.py"))) return here;
            using var s = typeof(Builder).Assembly.GetManifestResourceStream("payload.zip");
            if (s == null) return here;
            var stamp = s.Length + "-" + typeof(Builder).Assembly.ManifestModule.ModuleVersionId.ToString("N");
            var root = Path.Combine(Home, "program");
            var dir = Path.Combine(root, stamp);
            var ready = Path.Combine(dir, "ready.txt");
            if (!File.Exists(ready))
            {
                try { if (Directory.Exists(root)) Directory.Delete(root, true); } catch { }
                Directory.CreateDirectory(dir);
                using (var zip = new System.IO.Compression.ZipArchive(s)) System.IO.Compression.ZipFileExtensions.ExtractToDirectory(zip, dir, true);
                File.WriteAllText(ready, "ok");
            }
            return dir;
        }
        public static string Home => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "RE1 Disc Builder");
        public string Work => Path.Combine(Home, "work");
        public string LogFile => Path.Combine(Home, "last build.txt");

        public Dictionary<string, string> Games = new();
        public List<string> Modes = new();
        public string Output = "";
        public List<Mod> Mods = new();

        /// (fraction 0..1, what is happening). Called on the build's own thread.
        public Action<double, string> Progress;
        /// The latest line of detail under the bar: what file or part is being made now.
        public Action<string> Detail;
        public CancellationToken Stop;

        StreamWriter log;

        void Log(string line) { lock (this) { log?.WriteLine(line); log?.Flush(); } }

        // The share of the bar each part takes.
        const double MakeShare = .55, IsoShare = .35;

        public void Run()
        {
            Directory.CreateDirectory(Home);
            using (log = new StreamWriter(LogFile, false))
            {
                Log("Disc Builder, " + DateTime.Now);
                foreach (var g in Games) Log($"game {g.Key}: {g.Value}");
                Log("modes: " + string.Join(", ", Modes));
                try { Build(); }
                catch (Exception e) { Log("FAILED: " + e); throw; }
                finally { log = null; }
            }
        }

        void Build()
        {
            // 1. the added files
            if (Directory.Exists(Work)) Directory.Delete(Work, true);
            Directory.CreateDirectory(Work);
            // the mods the player added, checked again as they are copied out
            foreach (var m in Mods)
                foreach (var f in m.Files)
                {
                    if (!DiscBuilder.Mods.Extract(f, m.Found[f.Disc], Path.Combine(Work, "mods", f.Disc.Replace('/', Path.DirectorySeparatorChar))))
                        throw new BuildError($"The mod \"{m.Name}\" could not be read from {m.Found[f.Disc].Split('|')[0]}. Find it again with Find my games.");
                    Log("mod " + f.Disc + " from " + m.Found[f.Disc]);
                }
            var job = Path.Combine(Work, "job.json");
            File.WriteAllText(job, JsonSerializer.Serialize(new { games = Games, modes = Modes, app = App, work = Work }));
            var python = Path.Combine(App, "python", "python.exe");
            var psi = new ProcessStartInfo(python) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true,
                WorkingDirectory = Work, StandardOutputEncoding = System.Text.Encoding.UTF8, StandardErrorEncoding = System.Text.Encoding.UTF8 };
            psi.ArgumentList.Add("-u"); psi.ArgumentList.Add(Path.Combine(App, "recipe.py")); psi.ArgumentList.Add(job);
            psi.Environment["PYTHONIOENCODING"] = "utf-8";
            string failed = null; bool done = false;
            using (var p = Process.Start(psi))
            {
                p.ErrorDataReceived += (s, e) => { if (e.Data != null) Log("  ! " + e.Data); };
                p.BeginErrorReadLine();
                string line;
                while ((line = p.StandardOutput.ReadLine()) != null)
                {
                    Log(line);
                    if (Stop.IsCancellationRequested) { try { p.Kill(true); } catch { } throw new OperationCanceledException(); }
                    var parts = line.Split(' ', 4);
                    if (parts[0] == "STEP" && parts.Length == 4 && int.TryParse(parts[1], out int i) && int.TryParse(parts[2], out int n))
                    {
                        Progress?.Invoke(MakeShare * (i - 1) / Math.Max(1, n), parts[3]);
                        Detail?.Invoke($"Step {i} of {n}");
                    }
                    else if (parts[0] != "FAIL" && parts[0] != "DONE" && line.Trim().Length > 0)
                        Detail?.Invoke(line.Trim());
                    else if (parts[0] == "FAIL") failed = line[5..];
                    else if (parts[0] == "DONE") done = true;
                }
                p.WaitForExit();
                if (failed != null) throw new BuildError(failed);
                if (p.ExitCode != 0 || !done) throw new BuildError("Making the files stopped unexpectedly. The details are in \"" + LogFile + "\".");
            }

            // 2. the ISO
            Progress?.Invoke(MakeShare, "Writing the disc");
            var gog = Games["gog"];
            var iso = new Iso();
            iso.Add("1ST_READ.BIN", Path.Combine(App, "game", "1ST_READ.BIN"));
            foreach (var folder in new[] { "Data", "Effspr", "Enemy", "Item_m1", "Item_m2", "Movie", "Objspr", "Players", "Sound",
                                           "Stage1", "Stage2", "Stage3", "Stage4", "Stage5", "Stage6", "Stage7", "Voice" })
            {
                var real = Directory.EnumerateDirectories(gog).FirstOrDefault(d => string.Equals(Path.GetFileName(d), folder, StringComparison.OrdinalIgnoreCase));
                if (real == null) throw new BuildError($"The PC game's {folder} folder is missing ({gog}).");
                iso.AddTree("USA/" + folder, real);
            }
            var added = Path.Combine(Work, "overrides", "USA");
            if (Directory.Exists(added)) iso.AddTree("USA", added);
            var isoPath = Path.Combine(Work, "disc.iso");
            iso.Write(Path.Combine(App, "game", "IP.BIN"), isoPath, (f, name) =>
            {
                if (Stop.IsCancellationRequested) throw new OperationCanceledException();
                Progress?.Invoke(MakeShare + IsoShare * f, "Writing the disc");
            });

            // 3. the CDI
            Progress?.Invoke(MakeShare + IsoShare, "Making the CDI");
            Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(Output)));
            var cdi = new ProcessStartInfo(Path.Combine(App, "bin", "cdi4dc.exe")) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
            cdi.ArgumentList.Add(isoPath); cdi.ArgumentList.Add(Output);
            using (var p = Process.Start(cdi))
            {
                var outText = p.StandardOutput.ReadToEnd(); var errText = p.StandardError.ReadToEnd();
                p.WaitForExit();
                Log(outText); Log(errText);
                if (p.ExitCode != 0 || !File.Exists(Output)) throw new BuildError("Making the CDI failed. The details are in \"" + LogFile + "\".");
            }
            Log("folder names taken out of the image: " + ForgetFolder(Output));
            File.Delete(isoPath);
            Progress?.Invoke(1, "Done");
            Log("disc: " + Output + ", " + new FileInfo(Output).Length / 1048576 + " MB");
        }
        // cdi4dc writes the image's full path into it (a length byte, then the text, once per track, in the
        // list at the end of the file). A disc image shouldn't carry the folder names of the PC that made it,
        // so the folders are overwritten, at the same length: C:\____\name.cdi. Nothing reads that text.
        static int ForgetFolder(string cdiPath)
        {
            int done = 0;
            try
            {
                using (var f = new FileStream(cdiPath, FileMode.Open, FileAccess.ReadWrite))
                {
                    int span = (int)Math.Min(f.Length, 1 << 20);
                    var tail = new byte[span];
                    f.Seek(-span, SeekOrigin.End); f.ReadExactly(tail, 0, span);
                    for (int i = 1; i + 3 < span; i++)
                    {
                        if (tail[i + 1] != ':' || tail[i + 2] != '\\' || !char.IsAsciiLetter((char)tail[i])) continue;
                        int len = tail[i - 1], end = i + len;                    // the text is tail[i..end)
                        if (len < 8 || end > span) continue;
                        if (tail[end - 4] != '.' || (tail[end - 3] | 0x20) != 'c' || (tail[end - 2] | 0x20) != 'd' || (tail[end - 1] | 0x20) != 'i') continue;
                        int name = Array.LastIndexOf(tail, (byte)'\\', end - 1, len - 2);   // the backslash before the file name
                        for (int k = i + 3; k < name; k++) tail[k] = (byte)'_';
                        done++; i = end;
                    }
                    if (done > 0) { f.Seek(-span, SeekOrigin.End); f.Write(tail, 0, span); }
                }
            }
            catch (IOException) { }
            return done;
        }
    }

    public class BuildError : Exception { public BuildError(string m) : base(m) { } }
}
