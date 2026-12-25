// The Disc Builder's window. One screen, three steps left to right: 1 your games, 2 what goes on the
// disc, 3 the disc itself and Build. Games are found by what is inside them (Identify.cs): one folder
// picked or dropped is searched for all of them, and each is checked for the right version. Choices
// are remembered between runs. Build opens the build screen; the build itself is not connected yet.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace DiscBuilder
{
    // What is remembered between runs (%AppData%\RE1 Disc Builder\settings.json).
    class Saved
    {
        public Dictionary<string, string> Games { get; set; } = new Dictionary<string, string>();
        public List<string> Ticked { get; set; } = new List<string>();
        public string Preset { get; set; } = "first";
        public string Output { get; set; }
        public Dictionary<string, string> Mods { get; set; } = new Dictionary<string, string>();   // disc path -> where the file was found
        static string File => System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "RE1 Disc Builder", "settings.json");
        public static Saved Load() { try { return JsonSerializer.Deserialize<Saved>(System.IO.File.ReadAllText(File)) ?? new Saved(); } catch { return null; } }
        public void Store() { try { Directory.CreateDirectory(System.IO.Path.GetDirectoryName(File)); System.IO.File.WriteAllText(File, JsonSerializer.Serialize(this)); } catch { } }
    }

    class MainWindow : Window
    {
        const string Bin = "Disc image|*.cue;*.bin;*.img;*.iso", Dc = "Dreamcast disc|*.gdi;*.cdi";
        readonly List<Source> Sources = new List<Source> {
            new Source { Id = "gog", Name = "Resident Evil (GOG PC)", Short = "the GOG game", Required = true, Folder = true },
            new Source { Id = "dc", Name = "Director's Cut (PS1)", Short = "the Director's Cut", Filter = Bin },
            new Source { Id = "ds", Name = "Deadly Silence (DS)", Short = "Deadly Silence", Filter = "DS cartridge|*.nds" },
            new Source { Id = "sat", Name = "Resident Evil (Saturn)", Short = "the Saturn disc", Filter = Bin },
            new Source { Id = "bio", Name = "Bio Hazard (Japan, PS1)", Short = "Bio Hazard", Filter = Bin },
            new Source { Id = "re2a", Name = "Resident Evil 2, disc 1", Short = "RE2 disc 1", Filter = Dc },
            new Source { Id = "re2b", Name = "Resident Evil 2, disc 2", Short = "RE2 disc 2", Filter = Dc },
            new Source { Id = "re3", Name = "Resident Evil 3", Short = "RE3", Filter = Dc },
            new Source { Id = "proto", Name = "1995 prototype", Short = "the 1995 prototype", Filter = Bin },
            new Source { Id = "trial", Name = "1996 trial edition", Short = "the 1996 trial", Filter = Bin },
        };
        // Two groups, each line named for what a player gets and said in one line underneath.
        readonly List<Mode> Modes = new List<Mode> {
            new Mode { Id = "orig", Group = "Ways to play", Name = "Original game", Mb = 607, Colour = Ui.Hex("#E9DFC9"), Needs = new[] { "gog" }, Locked = true, Desc = "The 1996 game as it shipped, made for the Dreamcast." },
            new Mode { Id = "arr", Group = "Ways to play", Name = "Director's Cut", Mb = 22, Colour = Ui.Hex("#D0A24A"), Needs = new[] { "gog", "dc" }, Desc = "The remixed Arrange game: new camera angles, items and enemies." },
            new Mode { Id = "reb", Group = "Ways to play", Name = "Rebirth", Mb = 41, Colour = Ui.Hex("#C4271F"), Needs = new[] { "gog", "dc", "ds" }, Wip = true, Desc = "Deadly Silence's version: harder enemies, new puzzles, knife fights." },
            new Mode { Id = "bat", Group = "Ways to play", Name = "Battle Game", Mb = 3, Colour = Ui.Hex("#5A8FB8"), Needs = new[] { "gog", "sat" }, Desc = "The Saturn's bonus mode: fight room to room against the clock." },
            new Mode { Id = "ext", Group = "Ways to play", Name = "Extreme Battle", Mb = 1, Colour = Ui.Hex("#B86A4A"), Needs = new[] { "gog", "dc", "ds", "re2a" }, Wip = true, Desc = "RE2-style bonus run through the whole game with set weapons." },
            new Mode { Id = "knife", Group = "Ways to play", Name = "Master of Knifing", Mb = 12, Colour = Ui.Hex("#4F9C86"), Needs = new[] { "gog", "ds" }, Wip = true, Desc = "Deadly Silence's knife-only challenge stages." },
            new Mode { Id = "cos", Group = "Extras", Name = "Extra outfits", Mb = 11, Colour = Ui.Hex("#8A6AA8"), Needs = new[] { "gog" }, Desc = "New outfits for Chris, Jill, Rebecca and Barry." },
            new Mode { Id = "dress", Group = "Extras", Name = "Jill's cocktail dress", Mb = 1, Colour = Ui.Hex("#B070A0"), Needs = new[] { "gog", "trial" }, Desc = "An outfit only seen in the 1996 trial edition." },
            new Mode { Id = "pics", Group = "Extras", Name = "File pictures", Mb = 1, Colour = Ui.Hex("#A88B5C"), Needs = new[] { "gog" }, AnyOf = new[] { "bio", "sat" }, Desc = "A picture behind each file you read, as in the Japanese release." },
            new Mode { Id = "skip", Group = "Extras", Name = "Skip cutscenes", Mb = 1, Colour = Ui.Hex("#7D93B3"), Needs = new[] { "gog" }, Wip = true, Desc = "Press Start to skip a scene you've seen." },
            new Mode { Id = "tick", Group = "Extras", Name = "Saturn Ticks", Mb = 1, Colour = Ui.Hex("#7A9A5A"), Needs = new[] { "gog", "sat" }, Desc = "The Saturn's Ticks in the caves, with their own cries." },
            new Mode { Id = "vmu", Group = "Extras", Name = "VMU and memory card pictures", Mb = 1, Colour = Ui.Hex("#8AA0B0"), Needs = new[] { "gog", "re3" }, Desc = "Pictures on the VMU screen and the memory card screen, as in RE3." },
            new Mode { Id = "grab", Group = "Extras", Name = "Grab escape and injury movement", Mb = 1, Colour = Ui.Hex("#6FA08C"), Needs = new[] { "gog", "re3" }, Desc = "Struggle free when an enemy grabs you, as in RE3." },
            new Mode { Id = "voice", Group = "Extras", Name = "Female zombie in the lab", Mb = 1, Colour = Ui.Hex("#9AA06A"), Needs = new[] { "gog", "re2a" }, Desc = "A new zombie in the lab, with RE2's female zombie voice." },
            new Mode { Id = "proto", Group = "Extras", Name = "Prototype enemy looks", Mb = 1, Colour = Ui.Hex("#8C7A5C"), Needs = new[] { "gog", "proto" }, Desc = "Now and then an enemy looks as it did in the 1995 prototype." },
        };
        readonly HashSet<string> On = new HashSet<string>();
        bool wip = false, ready = false; string preset = "first", output;
        readonly DiscView disc = new DiscView();
        readonly TextBlock verdict = Ui.T("", 16, Ui.Ink, true), verdictSub = Ui.T("", 13.5, Ui.Soft), scanNote = Ui.T("", 13, Ui.Soft);
        readonly WrapPanel legend = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(0, 8, 0, 0) };
        readonly StackPanel modeList = new StackPanel(), sourceList = new StackPanel(), presetRow = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 0, 0, 10) };
        readonly Grid layers = new Grid();
        Border dropHint;

        Source Src(string id) => Sources.First(s => s.Id == id);
        bool Usable(Mode m) => m.Needs.All(n => Src(n).Have) && (m.AnyOf.Length == 0 || m.AnyOf.Any(n => Src(n).Have)) && (!m.Wip || wip);
        // What a mode still needs, in words ("the Director's Cut", "Bio Hazard or the Saturn disc").
        List<string> Missing(Mode m)
        {
            var list = m.Needs.Where(n => !Src(n).Have).Select(n => Src(n).Short).ToList();
            if (m.AnyOf.Length > 0 && !m.AnyOf.Any(n => Src(n).Have)) list.Add(string.Join(" or ", m.AnyOf.Select(n => Src(n).Short)));
            return list;
        }
        int Total => Modes.Where(m => On.Contains(m.Id)).Sum(m => m.Mb);

        public MainWindow()
        {
            Title = "Disc Builder - Resident Evil for Dreamcast"; Width = 1440; Height = 960; MinWidth = 1280; MinHeight = 900;
            Background = Ui.B(Ui.Bg); FontFamily = Ui.Body; WindowStartupLocation = WindowStartupLocation.CenterScreen;
            if (Demo)
            {
                // one fixed tall shape; Windows scales it for bigger screens
                Width = 560; Height = 900; MinWidth = 0; MinHeight = 0; ResizeMode = ResizeMode.CanMinimize; Background = Brushes.Black;
                Icon = System.Windows.Media.Imaging.BitmapFrame.Create(new Uri("pack://application:,,,/art/icon.png"));   // the zombie's head
            }
            var root = new DockPanel();
            if (!Demo) {
            var head = Header(); DockPanel.SetDock(head, Dock.Top); root.Children.Add(head);
            var cols = new Grid { Margin = new Thickness(32, 22, 32, 24) };
            cols.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(0.85, GridUnitType.Star) });
            cols.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1.3, GridUnitType.Star) });
            cols.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(0.9, GridUnitType.Star) });
            var games = GamesColumn(); games.Margin = new Thickness(0, 0, 22, 0); cols.Children.Add(games);
            var modes = ModesColumn(); modes.Margin = new Thickness(11, 0, 11, 0); Grid.SetColumn(modes, 1); cols.Children.Add(modes);
            var right = DiscColumn(); right.Margin = new Thickness(22, 0, 0, 0); Grid.SetColumn(right, 2); cols.Children.Add(right);
            root.Children.Add(cols);
            }
            layers.Children.Add(Demo ? DemoLayout() : root);
            // dropping a folder or files anywhere on the window looks through them
            dropHint = new Border { Background = new SolidColorBrush(Color.FromArgb(215, 14, 13, 11)), Visibility = Visibility.Collapsed, IsHitTestVisible = false,
                Child = new Border { BorderBrush = Ui.B(Ui.Ochre), BorderThickness = new Thickness(3), CornerRadius = new CornerRadius(16), Margin = new Thickness(40),
                    Child = Center(Ui.T("Drop to look for your games in here", 30, Ui.Ink, true, Ui.Display)) } };
            layers.Children.Add(dropHint);
            Content = layers;
            AllowDrop = true;
            DragEnter += (s, e) => { if (e.Data.GetDataPresent(DataFormats.FileDrop)) dropHint.Visibility = Visibility.Visible; };
            DragLeave += (s, e) => dropHint.Visibility = Visibility.Collapsed;
            Drop += (s, e) => { dropHint.Visibility = Visibility.Collapsed; if (e.Data.GetData(DataFormats.FileDrop) is string[] paths) Look(paths); };
            Restore();
            ready = true;
            Refresh();
        }

        static UIElement Center(UIElement e) { if (e is FrameworkElement f) { f.HorizontalAlignment = HorizontalAlignment.Center; f.VerticalAlignment = VerticalAlignment.Center; } return e; }

        // Last time's games and choices, each game checked again; the first time, the usual places.
        void Restore()
        {
            var saved = Saved.Load();
            if (saved != null)
            {
                foreach (var kv in saved.Games) { var f = Identify.File(kv.Value); if (f != null && f.Ok && f.Slot == kv.Key) Take(f); }
                foreach (var kv in saved.Mods ?? new Dictionary<string, string>())
                {
                    var mf = Mods.All.SelectMany(m => m.Files).FirstOrDefault(f => f.Disc == kv.Key);
                    if (mf != null && Mods.StillThere(kv.Value)) Mods.Of(mf).Found[mf.Disc] = kv.Value;
                }
                output = saved.Output; preset = saved.Preset ?? "";
                On.Clear(); On.Add("orig"); foreach (var t in saved.Ticked) On.Add(t);
                Prune();
                return;
            }
            var spots = new List<string> { @"F:\NonSteam\Resident Evil GOG\USA", @"C:\GOG Games\Resident Evil\USA", @"C:\Program Files (x86)\GOG Galaxy\Games\Resident Evil\USA" };
            var dir = new DirectoryInfo(AppContext.BaseDirectory);
            while (dir != null && !Directory.Exists(System.IO.Path.Combine(dir.FullName, "RE Deadly Silence"))) dir = dir.Parent;
            if (dir != null) foreach (var sub in new[] { "Resident Evil Directors Cut", "RE Deadly Silence", "Saturn RE1", "Bio 1 ps1", "RE2", "RE3", "Resident Evil 1995 08 04 Prototype", "Biohazard - Trial Version" })
                spots.Add(System.IO.Path.Combine(dir.FullName, sub));
            foreach (var spot in spots.Where(Directory.Exists))
                foreach (var f in Identify.Scan(spot)) if (f.Ok && !Src(f.Slot).Have) Take(f);
            // mod downloads usually sit in Downloads
            var downloads = System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Downloads");
            if (Directory.Exists(downloads))
                foreach (var (mf, at) in Mods.Scan(Directory.EnumerateFiles(downloads).Where(f => new[] { ".zip", ".rar", ".7z", ".emd", ".emw" }.Contains(System.IO.Path.GetExtension(f).ToLowerInvariant()))))
                    Mods.Of(mf).Found[mf.Disc] = at;
            SetPreset("first");
        }

        void Take(Found f) { var s = Src(f.Slot); s.Path = f.Path; s.Label = f.Label; s.Problem = null; s.BadPath = null; }

        void Remember()
        {
            if (!ready) return;
            new Saved { Games = Sources.Where(s => s.Have).ToDictionary(s => s.Id, s => s.Path), Ticked = On.ToList(), Preset = preset, Output = output,
                Mods = Mods.All.SelectMany(m => m.Found).ToDictionary(kv => kv.Key, kv => kv.Value) }.Store();
        }

        // Look through folders and files (picked or dropped) for every game, in the background.
        async void Look(IEnumerable<string> paths)
        {
            var list = paths.ToList();
            scanNote.Foreground = Ui.B(Ui.Soft);
            scanNote.Text = "Looking…";
            var scanned = await Task.Run(() =>
            {
                var all = new List<Found>();
                foreach (var p in list)
                {
                    if (Directory.Exists(p)) all.AddRange(Identify.Scan(p, n => { if (n % 25 == 0) Dispatcher.BeginInvoke(new Action(() => scanNote.Text = $"Looking… {n} files checked")); }));
                    else { var f = Identify.File(p); if (f != null) all.Add(f); }
                }
                Dispatcher.BeginInvoke(new Action(() => scanNote.Text = "Looking for mods…"));
                return (all, Mods.Scan(list));
            });
            var (results, modFiles) = scanned;
            int modsBefore = Mods.All.Count(m => m.Have);
            foreach (var (mf, at) in modFiles) Mods.Of(mf).Found[mf.Disc] = at;
            int newMods = Mods.All.Count(m => m.Have) - modsBefore;
            int good = 0, bad = 0;
            foreach (var f in results.Where(f => f.Ok)) { if (Src(f.Slot).Path != f.Path) good++; Take(f); }
            foreach (var f in results.Where(f => !f.Ok))
            {
                var s = Src(f.Slot);
                if (s.Have) continue;                       // a right one was found as well
                s.Problem = f.Problem; s.BadPath = f.Path; bad++;
            }
            scanNote.Text = results.Count == 0 && newMods == 0 ? "No Resident Evil games or mods found in there." :
                (good > 0 ? $"Found {good} game{(good == 1 ? "" : "s")}." : "Nothing new found.") + (bad > 0 ? $" {bad} {(bad == 1 ? "is" : "are")} the wrong version - see below." : "") +
                (newMods > 0 ? $" {newMods} mod{(newMods == 1 ? "" : "s")} found." : "");
            Prune(); Refresh();
        }

        // ---- the demo release's window (11 Dec 2026) --------------------------------------------------
        // Tall and black, the owner's zombie on the right, three steps down the left: 1 the games (the PC
        // game, the Director's Cut, Resident Evil 3), 2 what that puts on the disc (nothing to tick: each
        // game brings its part), 3 the size and Build. Nothing else is offered and no mods are used.
        public static bool Demo = true;
        public static readonly string[] DemoGames = { "gog", "dc", "re3", "sat" };
        static readonly Dictionary<string, (string version, string what)> DemoText = new Dictionary<string, (string, string)> {
            { "gog", ("GOG release, in English", "The whole game. Required.") },
            { "dc",  ("PlayStation, USA, SLUS-00551", "Adds Director's Cut (Arrange) and its outfits.") },
            { "re3", ("Dreamcast, USA, T1220N", "Adds grab escape, limping and VMU pictures.") },
            { "sat", ("Sega Saturn, USA, T-1221H", "Adds the Battle Game and the Saturn's Ticks.") },
        };
        static readonly Color Cream = Ui.Hex("#E9DFC9"), Blood = Ui.Hex("#C4271F");
        readonly StackPanel demoGames = new StackPanel(), demoDisc = new StackPanel();
        readonly TextBlock demoSize = Ui.T("", 12.5, Ui.Soft);
        readonly Border demoBar = new Border { Height = 5, CornerRadius = new CornerRadius(3), Background = new SolidColorBrush(Ui.Hex("#E9DFC9")), HorizontalAlignment = HorizontalAlignment.Left };
        readonly Grid demoBarBack = new Grid();

        // The demo's modes follow the games: the original and the owner's outfits always, Arrange and the
        // Director's Cut outfits with that disc (game_costumes), RE3's moves and pictures with RE3.
        void DemoModes()
        {
            On.Clear(); On.Add("orig"); On.Add("cos");
            if (Src("dc").Have) On.Add("arr");
            if (Src("re3").Have) { On.Add("grab"); On.Add("vmu"); }
            if (Src("sat").Have) { On.Add("bat"); On.Add("tick"); }   // the owner, 25 Dec 2026
        }

        static TextBlock Heading(string n, string text)
        {
            var t = new TextBlock { FontFamily = Ui.Display, FontSize = 19, Margin = new Thickness(0, 18, 0, 8) };
            t.Inlines.Add(new System.Windows.Documents.Run(n + "  ") { Foreground = Ui.B(Cream) });
            t.Inlines.Add(new System.Windows.Documents.Run(text) { Foreground = Ui.B(Blood) });
            return t;
        }

        static Border Card(UIElement child, bool lit = false) => new Border
        {
            Background = new SolidColorBrush(Color.FromArgb(215, 22, 18, 16)), BorderBrush = Ui.B(lit ? Blood : Ui.Hex("#3A332C")),
            BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(4), Padding = new Thickness(11, 7, 11, 7), Margin = new Thickness(0, 0, 0, 6), Child = child,
        };

        UIElement DemoLayout()
        {
            var g = new Grid { Background = Brushes.Black, ClipToBounds = true };
            var art = new System.Windows.Controls.Image { Source = new System.Windows.Media.Imaging.BitmapImage(new Uri("pack://application:,,,/art/zombie.jpg")),
                Stretch = Stretch.UniformToFill, HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Top, Width = 560, Margin = new Thickness(0, 60, -150, 0),
                OpacityMask = new LinearGradientBrush(new GradientStopCollection { new GradientStop(Colors.Transparent, 0), new GradientStop(Colors.Black, .45) }, 0) };
            g.Children.Add(art);
            var col = new StackPanel { Width = 330, HorizontalAlignment = HorizontalAlignment.Left, Margin = new Thickness(32, 28, 0, 0) };
            col.Children.Add(new System.Windows.Controls.Image { Source = new System.Windows.Media.Imaging.BitmapImage(new Uri("pack://application:,,,/art/title.png")), Width = 320, HorizontalAlignment = HorizontalAlignment.Left, Margin = new Thickness(0, 6, 0, 0) });
            col.Children.Add(new TextBlock { Text = "DREAMCAST DISC BUILDER", FontFamily = Ui.Display, FontSize = 19, Foreground = Ui.B(Cream), Margin = new Thickness(1, 6, 0, 0) });
            col.Children.Add(Heading("1", "YOUR GAMES"));
            col.Children.Add(demoGames);
            var links = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(1, 0, 0, 0) };
            links.Children.Add(Link("Look in a folder for all of them", () => { var d = new Microsoft.Win32.OpenFolderDialog { Title = "Choose a folder (or a whole drive) to look in" }; if (d.ShowDialog(this) == true) Look(new[] { d.FolderName }); }));
            links.Children.Add(Ui.T("   ·   ", 12, Ui.Dim));
            links.Children.Add(Link("Which versions?", ShowVersions));
            col.Children.Add(links);
            scanNote.FontSize = 12; scanNote.Margin = new Thickness(1, 4, 0, 0); col.Children.Add(scanNote);
            col.Children.Add(Heading("2", "ON YOUR DISC"));
            col.Children.Add(demoDisc);
            g.Children.Add(col);
            // step 3 at the foot of the window
            var foot = new StackPanel { Width = 330, HorizontalAlignment = HorizontalAlignment.Left, VerticalAlignment = VerticalAlignment.Bottom, Margin = new Thickness(32, 0, 0, 28) };
            var h3 = Heading("3", "YOUR DISC"); h3.Margin = new Thickness(0, 0, 0, 6); foot.Children.Add(h3);
            foot.Children.Add(demoSize);
            demoBarBack.Height = 5; demoBarBack.Margin = new Thickness(0, 6, 0, 12);
            demoBarBack.Children.Add(new Border { CornerRadius = new CornerRadius(3), Background = Ui.B(Ui.Hex("#2A2420")) });
            demoBarBack.Children.Add(demoBar);
            foot.Children.Add(demoBarBack);
            var build = new Border { Background = Ui.B(Ui.Hex("#A51F18")), CornerRadius = new CornerRadius(3), Padding = new Thickness(0, 12, 0, 12), Cursor = Cursors.Hand,
                Child = new TextBlock { Text = "BUILD DISC", FontFamily = Ui.Display, FontSize = 24, Foreground = Ui.B(Ui.Hex("#F4EBDD")), HorizontalAlignment = HorizontalAlignment.Center } };
            build.MouseEnter += (s, e) => build.Background = Ui.B(Ui.Hex("#C4271F"));
            build.MouseLeave += (s, e) => build.Background = Ui.B(Ui.Hex("#A51F18"));
            build.MouseLeftButtonUp += (s, e) => ShowBuild();
            foot.Children.Add(build);
            g.Children.Add(foot);
            return g;
        }

        static TextBlock Link(string text, Action click)
        {
            var t = Ui.T(text, 12, Ui.Soft); t.Cursor = Cursors.Hand; t.TextDecorations = TextDecorations.Underline;
            t.MouseEnter += (s, e) => t.Foreground = Ui.B(Cream); t.MouseLeave += (s, e) => t.Foreground = Ui.B(Ui.Soft);
            t.MouseLeftButtonUp += (s, e) => click();
            return t;
        }

        void DemoRefresh()
        {
            DemoModes();
            demoGames.Children.Clear();
            foreach (var id in DemoGames)
            {
                var s = Src(id);
                var (version, what) = DemoText[id];
                var gr = new Grid(); gr.ColumnDefinitions.Add(new ColumnDefinition()); gr.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
                var text = new StackPanel();
                var name = new TextBlock { FontSize = 13.5, Foreground = Ui.B(Ui.Ink) };
                name.Inlines.Add(new System.Windows.Documents.Run(Wanted.All.First(w => w.Slot == id).Game.Replace(" (PlayStation)", "").Replace(" (Dreamcast)", "").Replace(" (Sega Saturn)", " (Saturn)").Replace(" (PC)", "")));
                if (!s.Required) name.Inlines.Add(new System.Windows.Documents.Run("  optional") { Foreground = Ui.B(Ui.Dim), FontSize = 11.5 });
                text.Children.Add(name);
                if (s.Have) text.Children.Add(Ui.Line(s.Label, 11.5, Ui.Soft));
                else if (s.Problem != null) text.Children.Add(Ui.T(s.Problem, 11.5, Ui.Hex("#FF8F86")));
                else { text.Children.Add(Ui.Line(version, 11.5, Ui.Soft)); text.Children.Add(Ui.Line(what, 11.5, Ui.Dim)); }
                gr.Children.Add(text);
                var state = Ui.T(s.Have ? "Found" : s.Problem != null ? "Wrong version" : "Add", 12.5, s.Have ? Ui.Hex("#7FC48A") : s.Problem != null ? Ui.Hex("#FF8F86") : Ui.Ochre);
                state.VerticalAlignment = VerticalAlignment.Center; state.Margin = new Thickness(10, 0, 0, 0); Grid.SetColumn(state, 1); gr.Children.Add(state);
                var card = Card(gr); card.Cursor = Cursors.Hand;
                card.ToolTip = s.Have ? s.Path + "\nClick to change." : "Click to choose the folder it's in.";
                card.MouseEnter += (o, e) => card.BorderBrush = Ui.B(Ui.Soft); card.MouseLeave += (o, e) => card.BorderBrush = Ui.B(Ui.Hex("#3A332C"));
                card.MouseLeftButtonUp += (o, e) => Pick(s);
                demoGames.Children.Add(card);
            }
            demoDisc.Children.Clear();
            void Item(string text, bool on, string needs)
            {
                var row = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(1, 0, 0, 5) };
                var box = new Border { Width = 14, Height = 14, CornerRadius = new CornerRadius(2), BorderThickness = new Thickness(1.2), Margin = new Thickness(0, 1, 9, 0), VerticalAlignment = VerticalAlignment.Top,
                    BorderBrush = Ui.B(on ? Blood : Ui.Hex("#4A423A")), Background = Ui.B(on ? Blood : Colors.Transparent) };
                if (on) box.Child = new TextBlock { Text = "✓", FontSize = 10, FontWeight = FontWeights.Bold, Foreground = Ui.B(Ui.Ink), HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
                row.Children.Add(box);
                var t = new TextBlock { FontSize = 13, Foreground = Ui.B(on ? Ui.Ink : Ui.Dim), TextWrapping = TextWrapping.Wrap, Width = 300 };
                t.Inlines.Add(new System.Windows.Documents.Run(text));
                if (!on) t.Inlines.Add(new System.Windows.Documents.Run("  - add " + needs) { FontSize = 11.5, Foreground = Ui.B(Ui.Ochre) });
                row.Children.Add(t);
                demoDisc.Children.Add(row);
            }
            bool pc = Src("gog").Have, dc = Src("dc").Have, re3 = Src("re3").Have;
            Item("Original game", pc, "the PC game");
            Item("Nurse, Zero and Agent outfits", pc, "the PC game");
            Item("Director's Cut (Arrange mode)", dc, "the Director's Cut");
            Item("Director's Cut outfits", dc, "the Director's Cut");
            Item("Grab escape and injury movement", re3, "Resident Evil 3");
            Item("VMU and memory card pictures", re3, "Resident Evil 3");
            bool sat = Src("sat").Have;
            Item("Battle Game", sat, "the Saturn disc");
            Item("Saturn Ticks (enemy variety)", sat, "the Saturn disc");
            int total = Total;
            demoSize.Text = $"{total} MB of 703 - fits a CD-R, or a GDEMU or SD card";
            demoBar.Width = 330.0 * Math.Min(1, total / 703.0);
            Remember();
        }

        UIElement Header()
        {
            var left = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            left.Children.Add(Ui.T("Disc Builder", 40, Ui.Ink, true, Ui.Display));
            var sub = Ui.T("Resident Evil for Dreamcast, built from the games you own", 15, Ui.Soft);
            sub.VerticalAlignment = VerticalAlignment.Bottom; sub.Margin = new Thickness(16, 0, 0, 9); left.Children.Add(sub);
            var g = new Grid(); g.ColumnDefinitions.Add(new ColumnDefinition()); g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.Children.Add(left);
            var w = new CheckBox { Content = Ui.T("Testing: let me add what's still being made", 13.5, Ui.Soft), VerticalAlignment = VerticalAlignment.Center };
            w.Checked += (s, e) => { wip = true; Prune(); Refresh(); }; w.Unchecked += (s, e) => { wip = false; Prune(); Refresh(); };
            Grid.SetColumn(w, 1); g.Children.Add(w);
            return new Border { Padding = new Thickness(32, 14, 32, 12), BorderBrush = Ui.B(Ui.Edge), BorderThickness = new Thickness(0, 0, 0, 1),
                Background = new LinearGradientBrush(Ui.Hex("#1A0F0D"), Ui.Bg, 90), Child = g };
        }

        FrameworkElement GamesColumn()
        {
            var p = new DockPanel();
            var h = Ui.Heading("1", "Your games", "Point it at a folder, or drop one here: it finds every game inside and checks the version.");
            DockPanel.SetDock(h, Dock.Top); p.Children.Add(h);
            var row = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 0, 0, 6) };
            var find = Ui.Button("Find my games…", () =>
            {
                var d = new Microsoft.Win32.OpenFolderDialog { Title = "Choose a folder (or a whole drive) to look in" };
                if (d.ShowDialog(this) == true) Look(new[] { d.FolderName });
            }, size: 14);
            find.Background = Ui.B(Ui.Hex("#2A2118")); find.BorderBrush = Ui.B(Ui.Ochre); find.Tag = Ui.Ochre; ((TextBlock)find.Child).Foreground = Ui.B(Ui.Ochre);
            row.Children.Add(find);
            var which = Ui.Button("Which versions do I need?", ShowVersions, size: 14); which.Margin = new Thickness(8, 0, 0, 0);
            row.Children.Add(which);
            DockPanel.SetDock(row, Dock.Top); p.Children.Add(row);
            scanNote.Margin = new Thickness(2, 2, 0, 8); scanNote.MinHeight = 18;
            DockPanel.SetDock(scanNote, Dock.Top); p.Children.Add(scanNote);
            p.Children.Add(sourceList);
            return p;
        }

        FrameworkElement ModesColumn()
        {
            var p = new DockPanel();
            var h = Ui.Heading("2", "What goes on it", "Pick a starting point, then tick what you want."); DockPanel.SetDock(h, Dock.Top); p.Children.Add(h);
            DockPanel.SetDock(presetRow, Dock.Top); p.Children.Add(presetRow);
            // more rows than fit: the list scrolls (the bar shows only when needed)
            modeList.Margin = new Thickness(0, 0, 6, 0);
            p.Children.Add(new ScrollViewer { Content = modeList, VerticalScrollBarVisibility = ScrollBarVisibility.Auto });
            return p;
        }

        FrameworkElement DiscColumn()
        {
            var g = new Grid();
            g.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            g.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
            g.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            g.Children.Add(Ui.Heading("3", "Your disc", "A CD-R holds 703 MB. A GDEMU or SD card drive takes any size."));
            disc.Margin = new Thickness(6);
            Grid.SetRow(disc, 1); g.Children.Add(disc);
            var foot = new StackPanel();
            verdict.HorizontalAlignment = HorizontalAlignment.Center; verdict.TextAlignment = TextAlignment.Center;
            verdictSub.HorizontalAlignment = HorizontalAlignment.Center; verdictSub.TextAlignment = TextAlignment.Center; verdictSub.Margin = new Thickness(0, 2, 0, 0);
            foot.Children.Add(verdict); foot.Children.Add(verdictSub); foot.Children.Add(legend);
            var build = Ui.Button("Build disc…", ShowBuild, true); build.MinWidth = 220; build.HorizontalAlignment = HorizontalAlignment.Center; build.Margin = new Thickness(0, 14, 0, 0);
            foot.Children.Add(build);
            Grid.SetRow(foot, 2); g.Children.Add(foot);
            return g;
        }

        void SetPreset(string p)
        {
            preset = p; On.Clear(); On.Add("orig");
            if (p == "first") { On.Add("arr"); On.Add("cos"); }
            if (p == "all") foreach (var m in Modes) if (Usable(m)) On.Add(m.Id);
            Prune(); Refresh();
        }
        void Prune() { foreach (var m in Modes) if (!m.Locked && !Usable(m)) On.Remove(m.Id); }

        void Refresh()
        {
            if (!ready) return;
            if (Demo) { DemoRefresh(); return; }
            int total = Total, over = total - DiscView.CdMb;
            disc.On = Modes.Where(m => On.Contains(m.Id)).ToList(); disc.InvalidateVisual();
            if (over > 0)
            {
                verdict.Text = $"{over} MB more than a CD-R holds"; verdict.Foreground = Ui.B(Ui.Over);
                verdictSub.Text = "Fine for a GDEMU or SD card. To burn a CD-R, take something off.";
            }
            else
            {
                verdict.Text = $"Fits on a CD-R, {-over} MB to spare"; verdict.Foreground = Ui.B(Ui.Ink);
                verdictSub.Text = "Burn it, or put it on a GDEMU or SD card.";
            }
            legend.Children.Clear();
            foreach (var m in disc.On)
            {
                var sp = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(7, 2, 7, 2) };
                sp.Children.Add(new Border { Width = 10, Height = 10, CornerRadius = new CornerRadius(3), Background = Ui.B(m.Colour), Margin = new Thickness(0, 0, 6, 0) });
                sp.Children.Add(Ui.T(m.Name, 13, Ui.Soft)); legend.Children.Add(sp);
            }
            presetRow.Children.Clear();
            foreach (var (id, name) in new[] { ("first", "First release"), ("all", "Everything ready"), ("min", "Smallest") })
            {
                var b = Ui.Button(name, () => SetPreset(id), size: 14); b.Margin = new Thickness(0, 0, 8, 0);
                if (preset == id) { b.BorderBrush = Ui.B(Ui.Ochre); b.Tag = Ui.Ochre; ((TextBlock)b.Child).Foreground = Ui.B(Ui.Ochre); }
                presetRow.Children.Add(b);
            }
            modeList.Children.Clear();
            foreach (var grp in Modes.Select(m => m.Group).Distinct())
            {
                var h = Ui.T(grp, 14, Ui.Soft, true); h.Margin = new Thickness(2, modeList.Children.Count == 0 ? 0 : 6, 0, 4);
                modeList.Children.Add(h);
                foreach (var m in Modes.Where(m => m.Group == grp)) modeList.Children.Add(ModeRow(m));
            }
            sourceList.Children.Clear();
            foreach (var s in Sources) sourceList.Children.Add(SourceRow(s));
            sourceList.Children.Add(ModsRow());
            Remember();
        }

        // A mode: tick, name with a line saying what it is, and on the right its size - or why it can't be
        // ticked yet (still being made, or a game it needs).
        UIElement ModeRow(Mode m)
        {
            bool on = On.Contains(m.Id), ok = Usable(m);
            var missing = Missing(m);
            var g = new Grid();
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.ColumnDefinitions.Add(new ColumnDefinition());
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            var tick = new Border { Width = 20, Height = 20, CornerRadius = new CornerRadius(5), Margin = new Thickness(0, 0, 12, 0), VerticalAlignment = VerticalAlignment.Center,
                Background = Ui.B(on ? Ui.Red : Ui.Bg), BorderBrush = Ui.B(on ? Ui.Red : (ok ? Ui.Soft : Ui.Edge)), BorderThickness = new Thickness(1.5) };
            if (on) tick.Child = new TextBlock { Text = "✓", FontSize = 13, FontWeight = FontWeights.Bold, Foreground = Ui.B(Ui.Ink), HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
            if (m.Locked) tick.Opacity = .7;
            g.Children.Add(tick);
            var text = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            text.Children.Add(Ui.Line(m.Name, 14.5, ok || on ? Ui.Ink : Ui.Soft, true));
            text.Children.Add(Ui.Line(m.Desc, 12.5, ok || on ? Ui.Soft : Ui.Dim));
            Grid.SetColumn(text, 1); g.Children.Add(text);
            UIElement right;
            if (m.Wip && !wip) right = Pill("Coming later", "#3A1715", "#FF9A92");
            else if (missing.Count > 0) right = Pill("Needs " + string.Join(" + ", missing), "#2C2618", "#D0A24A");
            else { var t = Ui.T(m.Mb < 2 ? "under 2 MB" : m.Mb + " MB", 13.5, Ui.Soft); t.VerticalAlignment = VerticalAlignment.Center; t.Margin = new Thickness(10, 0, 0, 0); right = t; }
            Grid.SetColumn(right, 2); g.Children.Add(right);
            var card = new Border { Background = Ui.B(Ui.Panel), BorderThickness = new Thickness(5, 1, 1, 1), CornerRadius = new CornerRadius(8),
                Padding = new Thickness(12, 3, 12, 3), Margin = new Thickness(0, 0, 0, 3), Child = g, Opacity = (m.Wip && !wip) ? .7 : 1,
                ToolTip = m.Locked ? "Always on the disc." : null };
            card.BorderBrush = new LinearGradientBrush(new GradientStopCollection { new GradientStop(on ? m.Colour : Ui.Edge, 0), new GradientStop(on ? m.Colour : Ui.Edge, .008),
                new GradientStop(Ui.Edge, .008), new GradientStop(Ui.Edge, 1) }, 0);
            if (!m.Locked && (ok || on))
            {
                card.Cursor = Cursors.Hand;
                card.MouseLeftButtonUp += (s, e) => { if (!On.Remove(m.Id)) On.Add(m.Id); preset = ""; Refresh(); };
            }
            return card;
        }
        static Border Pill(string text, string bg, string fg) => new Border { Background = Ui.B(Ui.Hex(bg)), CornerRadius = new CornerRadius(10), Padding = new Thickness(8, 1, 8, 2),
            VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(10, 0, 0, 0), Child = Ui.T(text, 12.5, Ui.Hex(fg), true) };

        // Mods: one row for all of them - how many are found - and a panel listing each.
        UIElement ModsRow()
        {
            int have = Mods.All.Count(m => m.Have), all = Mods.All.Count;
            var g = new Grid();
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.ColumnDefinitions.Add(new ColumnDefinition());
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            var light = have == all ? Ui.Green : have > 0 ? Ui.Ochre : Ui.Edge;
            g.Children.Add(new Border { Width = 10, Height = 10, CornerRadius = new CornerRadius(5), Background = Ui.B(light), Margin = new Thickness(0, 0, 12, 0), VerticalAlignment = VerticalAlignment.Center });
            var text = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            text.Children.Add(Ui.Line("Mods by other people", 14.5, have > 0 ? Ui.Ink : Ui.Soft, true));
            text.Children.Add(Ui.Line(have == 0 ? "Costumes and weapon fixes you download yourself." : $"{have} of {all} found. Costumes and weapon fixes.", 12.5, have > 0 ? Ui.Green : Ui.Soft));
            Grid.SetColumn(text, 1); g.Children.Add(text);
            var b = Ui.Button(have == 0 ? "Add" : "See", ShowMods, size: 13.5); b.VerticalAlignment = VerticalAlignment.Center; b.Margin = new Thickness(10, 0, 0, 0);
            Grid.SetColumn(b, 2); g.Children.Add(b);
            return new Border { Background = Ui.B(Ui.Panel), BorderBrush = Ui.B(Ui.Edge), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(8),
                Padding = new Thickness(12, 4, 10, 4), Margin = new Thickness(0, 4, 0, 0), Child = g };
        }

        public void OpenMods() => ShowMods();
        void ShowMods()
        {
            var body = new StackPanel();
            body.Children.Add(Ui.T("These are other people's work, so they don't come with the Disc Builder. Download the ones you want, then use Find my games on the folder they're in (they can stay zipped) - or add a download here. Each is named in the game's credits.", 14.5, Ui.Soft));
            var grid = new Grid { Margin = new Thickness(0, 12, 0, 0) };
            foreach (var w in new[] { 2.6, 1.7, 1.1, 1.3 }) grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(w, GridUnitType.Star) });
            int r = 0;
            foreach (var m in Mods.All)
            {
                grid.RowDefinitions.Add(new RowDefinition());
                if (r > 0) { var line = new Border { BorderBrush = Ui.B(Ui.Edge), BorderThickness = new Thickness(0, 1, 0, 0) }; Grid.SetRow(line, r); Grid.SetColumnSpan(line, 4); grid.Children.Add(line); }
                var name = new StackPanel { Margin = new Thickness(0, 8, 12, 8) };
                name.Children.Add(Ui.Line((m.Have ? "✓  " : "") + m.Name, 14.5, m.Have ? Ui.Green : Ui.Ink, true));
                name.Children.Add(Ui.Line(m.What, 12.5, Ui.Soft));
                Grid.SetRow(name, r); grid.Children.Add(name);
                var by = Ui.T(m.Author, 13.5, Ui.Ink); by.TextWrapping = TextWrapping.Wrap; by.VerticalAlignment = VerticalAlignment.Center; by.Margin = new Thickness(0, 0, 12, 0);
                Grid.SetRow(by, r); Grid.SetColumn(by, 1); grid.Children.Add(by);
                var kind = Ui.T(m.Kind, 13.5, Ui.Soft); kind.VerticalAlignment = VerticalAlignment.Center;
                Grid.SetRow(kind, r); Grid.SetColumn(kind, 2); grid.Children.Add(kind);
                UIElement act;
                if (m.Page != null) { var page = m.Page; act = Ui.Button("Download page", () => Process.Start(new ProcessStartInfo(page) { UseShellExecute = true }), size: 13); }
                else act = Ui.T("Page not known yet", 12.5, Ui.Dim);
                ((FrameworkElement)act).VerticalAlignment = VerticalAlignment.Center; ((FrameworkElement)act).HorizontalAlignment = HorizontalAlignment.Left;
                Grid.SetRow(act, r); Grid.SetColumn(act, 3); grid.Children.Add(act);
                r++;
            }
            body.Children.Add(grid);
            var note = Ui.T("On Windows 10, unpack .rar and .7z downloads first; .zip works as it is.", 13, Ui.Dim); note.Margin = new Thickness(0, 10, 0, 0);
            body.Children.Add(note);
            ShowPanel("Mods", body, 1000, ("Add a download…", () =>
            {
                var d = new Microsoft.Win32.OpenFileDialog { Title = "Choose mod downloads", Multiselect = true, Filter = "Mod downloads|*.zip;*.rar;*.7z;*.emd;*.emw|All files|*.*" };
                if (d.ShowDialog(this) == true) { layers.Children.RemoveAt(layers.Children.Count - 1); Look(d.FileNames); }
            }, false));
        }

        string Unlocks(Source s)
        {
            var names = Modes.Where(m => (m.Needs.Contains(s.Id) || m.AnyOf.Contains(s.Id)) && m.Id != "orig").Select(m => m.Name).ToList();
            if (s.Required) return "The base game. Always needed.";
            return names.Count == 0 ? "Not needed by anything yet." : "Unlocks " + string.Join(", ", names) + ".";
        }

        // A game: status light, its name, then the version found (or the problem, or what it unlocks).
        UIElement SourceRow(Source s)
        {
            var g = new Grid();
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.ColumnDefinitions.Add(new ColumnDefinition());
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            var light = s.Have ? Ui.Green : s.Problem != null ? Ui.Hex("#FF6B60") : Ui.Edge;
            g.Children.Add(new Border { Width = 10, Height = 10, CornerRadius = new CornerRadius(5), Background = Ui.B(light), Margin = new Thickness(0, 0, 12, 0), VerticalAlignment = VerticalAlignment.Center });
            var text = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            text.Children.Add(Ui.Line(s.Name, 14.5, s.Have ? Ui.Ink : Ui.Soft, true));
            TextBlock second;
            if (s.Have) { second = Ui.Line("✓ " + s.Label, 12.5, Ui.Green); second.ToolTip = s.Path + "\n" + Unlocks(s); }
            else if (s.Problem != null) { second = Ui.T(s.Problem, 12.5, Ui.Hex("#FF8F86")); second.ToolTip = s.BadPath; }
            else { second = Ui.Line(Unlocks(s), 12.5, Ui.Soft); second.ToolTip = Unlocks(s); }
            text.Children.Add(second);
            Grid.SetColumn(text, 1); g.Children.Add(text);
            var buttons = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(10, 0, 0, 0) };
            buttons.Children.Add(Ui.Button(s.Have ? "Change" : "Add", () => Pick(s), size: 13.5));
            if ((s.Have && !s.Required) || s.Problem != null)
            {
                var x = Ui.Button("✕", () => { s.Path = null; s.Label = null; s.Problem = null; s.BadPath = null; Prune(); Refresh(); }, size: 13.5);
                x.Margin = new Thickness(6, 0, 0, 0); x.ToolTip = "Remove"; buttons.Children.Add(x);
            }
            Grid.SetColumn(buttons, 2); g.Children.Add(buttons);
            return new Border { Background = Ui.B(Ui.Panel), BorderBrush = Ui.B(s.Problem != null && !s.Have ? Ui.Hex("#5A2A26") : Ui.Edge), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(8),
                Padding = new Thickness(12, 4, 10, 4), Margin = new Thickness(0, 0, 0, 4), Child = g };
        }

        void Pick(Source s)
        {
            // Every game is found by its folder: the player points at the folder the game is in
            // and it is looked for inside (as "Find my games..." does, for this one line).
            var d = new Microsoft.Win32.OpenFolderDialog { Title = "Choose the folder " + s.Name + " is in" };
            if (d.ShowDialog(this) != true) return;
            var path = d.FolderName;
            var f = Identify.File(path);                       // the GOG game's own folder
            if (f == null || f.Slot != s.Id)
            {
                Mouse.OverrideCursor = Cursors.Wait;
                List<Found> all;
                try { all = Identify.Scan(path).ToList(); } finally { Mouse.OverrideCursor = null; }
                f = all.FirstOrDefault(x => x.Slot == s.Id && x.Ok) ?? all.FirstOrDefault(x => x.Slot == s.Id);
                if (f == null)
                {
                    var others = all.Where(x => x.Ok).ToList();
                    foreach (var o in others) if (!Src(o.Slot).Have) Take(o);
                    if (others.Count > 0) { Prune(); Refresh(); }
                    MessageBox.Show(this, $"There's no {s.Name} in that folder." +
                        (others.Count > 0 ? " It had " + string.Join(", ", others.Select(o => Src(o.Slot).Name).Distinct()) + ", which " + (others.Count == 1 ? "has" : "have") + " gone on " + (others.Count == 1 ? "its" : "their") + " own line." : ""),
                        "Disc Builder");
                    return;
                }
            }
            if (f == null) { MessageBox.Show(this, "That isn't a game the Disc Builder knows. \"Which versions do I need?\" lists the ones it takes.", "Disc Builder"); return; }
            if (f.Slot != s.Id) { var other = Src(f.Slot); MessageBox.Show(this, $"That's {other.Name}, not {s.Name} - it has gone on its own line.", "Disc Builder"); s = other; }
            if (!f.Ok) { s.Problem = f.Problem; s.BadPath = f.Path; if (!s.Have) { Prune(); Refresh(); } else MessageBox.Show(this, f.Problem, "Disc Builder"); return; }
            Take(f); Prune(); Refresh();
        }

        // ---- panels over the window -------------------------------------------------------------
        // In the window's own look: black, a thin edge, red headings in the title's lettering, cream text.
        static TextBlock Sec(string text, double top = 16) => new TextBlock { Text = text.ToUpperInvariant(), FontFamily = Ui.Display, FontSize = 16, Foreground = Ui.B(Cream), Margin = new Thickness(0, top, 0, 6) };

        static Border Btn(string text, Action click, bool primary = false, double size = 15)
        {
            Color off = primary ? Ui.Hex("#A51F18") : Color.FromArgb(0, 0, 0, 0), on = primary ? Ui.Hex("#C4271F") : Color.FromArgb(40, 233, 223, 201);
            var b = new Border { Background = Ui.B(off), BorderBrush = Ui.B(primary ? Ui.Hex("#A51F18") : Ui.Hex("#4A423A")), BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(3), Padding = primary ? new Thickness(22, 10, 22, 10) : new Thickness(14, 6, 14, 6), Cursor = Cursors.Hand, Focusable = true,
                Child = new TextBlock { Text = text.ToUpperInvariant(), FontFamily = Ui.Display, FontSize = primary ? size + 5 : size, Foreground = Ui.B(primary ? Ui.Hex("#F4EBDD") : Cream), HorizontalAlignment = HorizontalAlignment.Center } };
            b.MouseEnter += (s, e) => b.Background = Ui.B(on);
            b.MouseLeave += (s, e) => b.Background = Ui.B(off);
            b.MouseLeftButtonUp += (s, e) => click();
            b.KeyDown += (s, e) => { if (e.Key == Key.Enter || e.Key == Key.Space) click(); };
            return b;
        }

        static Border Box(UIElement child, double maxWidth) => new Border
        {
            Background = Ui.B(Ui.Hex("#0C0B0A")), BorderBrush = Ui.B(Ui.Hex("#3A332C")), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(4),
            Padding = new Thickness(24, 20, 24, 22), MaxWidth = maxWidth, Margin = new Thickness(18), HorizontalAlignment = HorizontalAlignment.Stretch,
            VerticalAlignment = VerticalAlignment.Center, Child = child,
        };

        static Grid Head(string title, Action close)
        {
            var head = new Grid(); head.ColumnDefinitions.Add(new ColumnDefinition()); head.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            head.Children.Add(new TextBlock { Text = title.ToUpperInvariant(), FontFamily = Ui.Display, FontSize = 26, Foreground = Ui.B(Blood), TextWrapping = TextWrapping.Wrap });
            if (close != null)
            {
                var x = new TextBlock { Text = "✕", FontSize = 16, Foreground = Ui.B(Ui.Soft), Cursor = Cursors.Hand, VerticalAlignment = VerticalAlignment.Top, Margin = new Thickness(12, 4, 0, 0), ToolTip = "Close" };
                x.MouseEnter += (s, e) => x.Foreground = Ui.B(Cream); x.MouseLeave += (s, e) => x.Foreground = Ui.B(Ui.Soft);
                x.MouseLeftButtonUp += (s, e) => close();
                Grid.SetColumn(x, 1); head.Children.Add(x);
            }
            return head;
        }

        void ShowPanel(string title, UIElement body, double width = 900, params (string, Action, bool)[] buttons)
        {
            var shade = new Border { Background = new SolidColorBrush(Color.FromArgb(225, 0, 0, 0)) };
            Action close = () => layers.Children.Remove(shade);
            var p = new StackPanel();
            p.Children.Add(Head(title, close));
            body.SetValue(FrameworkElement.MarginProperty, new Thickness(0, 6, 0, 0));
            p.Children.Add(body);
            foreach (var (text, act, primary) in buttons)
            {
                var b = Btn(text, act, primary); b.Margin = new Thickness(0, 18, 0, 0);
                if (!primary) b.HorizontalAlignment = HorizontalAlignment.Left;
                p.Children.Add(b);
            }
            shade.Child = Box(new ScrollViewer { Content = p, VerticalScrollBarVisibility = ScrollBarVisibility.Auto }, width);
            shade.MouseLeftButtonUp += (s, e) => { if (e.OriginalSource == shade) close(); };
            layers.Children.Add(shade);
        }

        // "Which versions do I need?": each game as a card - its name, the version and the ID on the disc,
        // and the files it is accepted as.
        public void OpenVersions() => ShowVersions();
        public void OpenBuild() => ShowBuild();
        void ShowVersions()
        {
            var body = new StackPanel();
            body.Children.Add(Ui.T(Demo ? "Only the PC game is needed. The others each add something. The Disc Builder checks the ID inside each file, so the file names don't matter: point it at the folder each game is in."
                                        : "Only the PC game is needed. The others each add something; the Disc Builder checks the ID inside each file, so the file names don't matter.", 13, Ui.Soft));
            foreach (var w in Wanted.All.Where(w => !Demo || DemoGames.Contains(w.Slot)))
            {
                bool have = Src(w.Slot).Have;
                var t = new StackPanel();
                var name = new TextBlock { FontSize = 13.5, Foreground = Ui.B(Ui.Ink), TextWrapping = TextWrapping.Wrap };
                name.Inlines.Add(new System.Windows.Documents.Run(w.Game));
                if (have) name.Inlines.Add(new System.Windows.Documents.Run("   Found") { Foreground = Ui.B(Ui.Hex("#7FC48A")), FontSize = 12 });
                t.Children.Add(name);
                t.Children.Add(Ui.T(w.Version + "  ·  " + w.Id, 12, Ui.Soft));
                t.Children.Add(Ui.T(w.Formats, 11.5, Ui.Dim));
                var c = Card(t); c.Margin = new Thickness(0, 10, 0, 0);
                body.Children.Add(c);
            }
            ShowPanel("Which versions do I need?", body, 560);
        }

        // Before building: the checks, where the disc is saved, what will happen, and Build.
        void ShowBuild()
        {
            var ticked = Modes.Where(m => On.Contains(m.Id)).ToList();
            int total = Total, over = total - DiscView.CdMb;
            if (string.IsNullOrEmpty(output)) output = System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "RESIDENT EVIL 1.cdi");
            var body = new StackPanel();
            var checks = new List<(bool, string)>();
            checks.Add((Src("gog").Have, Src("gog").Have ? "The PC game is there (" + Src("gog").Label + ")." : "The PC game is missing: add it first."));
            foreach (var m in ticked.Where(m => !m.Locked))
            {
                var missing = Missing(m);
                checks.Add((missing.Count == 0, missing.Count == 0 ? m.Name : m.Name + ": needs " + string.Join(" and ", missing) + "."));
            }
            var used = UsedMods(ticked);
            if (used.Count > 0) checks.Add((true, "Mods: " + string.Join(", ", used.Select(m => m.Name)) + "."));
            checks.Add((true, over > 0 ? $"About {total} MB: for a GDEMU or SD card (too big for a CD-R)." : $"About {total} MB: fits a CD-R, a GDEMU or an SD card."));
            body.Children.Add(Sec("Going on the disc", 8));
            foreach (var (ok, t) in checks)
            {
                var row = new Grid { Margin = new Thickness(0, 0, 0, 4) };
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(22) }); row.ColumnDefinitions.Add(new ColumnDefinition());
                row.Children.Add(Ui.T(ok ? "✓" : "✕", 13, ok ? Ui.Hex("#7FC48A") : Ui.Hex("#FF8F86"), true));
                var tb = Ui.T(t, 13, ok ? Ui.Ink : Ui.Hex("#FF8F86")); Grid.SetColumn(tb, 1); row.Children.Add(tb);
                body.Children.Add(row);
            }
            body.Children.Add(Sec("Save the disc as"));
            var saveRow = new Grid(); saveRow.ColumnDefinitions.Add(new ColumnDefinition()); saveRow.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            var where = Ui.T(output, 12.5, Ui.Soft); where.VerticalAlignment = VerticalAlignment.Center; where.Margin = new Thickness(0, 0, 12, 0); saveRow.Children.Add(where);
            var change = Btn("Change", () =>
            {
                var d = new Microsoft.Win32.SaveFileDialog { Title = "Save the disc as", FileName = System.IO.Path.GetFileName(output), InitialDirectory = System.IO.Path.GetDirectoryName(output), Filter = "Disc image (CDI)|*.cdi" };
                if (d.ShowDialog(this) == true) { output = d.FileName; where.Text = output; Remember(); }
            }, size: 14);
            change.VerticalAlignment = VerticalAlignment.Center;
            Grid.SetColumn(change, 1); saveRow.Children.Add(change);
            body.Children.Add(Card(saveRow));
            body.Children.Add(Ui.T("Building takes about 10 to 15 minutes.", 12, Ui.Dim));
            bool can = checks.All(c => c.Item1);
            if (can) ShowPanel("Build your disc", body, 560, ("Build", () => { layers.Children.RemoveAt(layers.Children.Count - 1); RunBuild(ticked); }, true));
            else
            {
                var note = Ui.T("Fix the crossed lines first: add the game it needs.", 13, Ui.Ochre); note.Margin = new Thickness(0, 14, 0, 0);
                body.Children.Add(note);
                ShowPanel("Build your disc", body, 560);
            }
        }

        // The mods that go on: weapon fixes always, costumes with Extra costumes.
        List<Mod> UsedMods(List<Mode> ticked) => Demo ? new List<Mod>() : Mods.All.Where(m => m.Have && (!m.Costume || ticked.Any(t => t.Id == "cos"))).ToList();

        // The build itself: what is happening now, a bar with its percentage, the step and the file being
        // made, the time so far, and Cancel; at the end, where the disc is. `preview` draws it part way
        // through without building (for --snap running).
        // What each part of the build is doing, said plainly under the bar (the parts are recipe.py's STEPS
        // and Builder.cs's own).
        static readonly Dictionary<string, string> Explain = new Dictionary<string, string> {
            { "Getting ready", "Setting up a work folder and the pictures that come with the Disc Builder." },
            { "Putting together the costumes", "Fitting the Nurse, Zero and Agent outfits onto the characters from your PC game." },
            { "Making the portraits and results pictures", "Making the status screen portraits and the end-of-game pictures." },
            { "Making the Extras menu", "Making the Extras menu: its pictures, the films list and the sound test." },
            { "Making the Director's Cut rooms", "Reading the Director's Cut disc and remaking its rooms, items and enemies for the Dreamcast. This is the longest part." },
            { "Making the extra outfits", "Copying the Director's Cut outfits from its disc." },
            { "Making the grab escapes", "Taking Resident Evil 3's grab and limping moves and fitting them to the RE1 characters." },
            { "Making the VMU pictures", "Making the VMU screen and memory card pictures from Resident Evil 3's." },
            { "Making the Saturn's Ticks", "Taking the Ticks and their cries from the Saturn disc and remaking them for the Dreamcast." },
            { "Making the Battle Game", "Reading the Saturn disc's Battle Game: its rooms, enemies and screens, and adding its music." },
            { "Making the weapon pictures", "Making each character's weapon pictures for the status screen." },
            { "Writing the disc", "Putting the game program and all of the files into one disc image." },
            { "Making the CDI", "Turning the disc image into a CDI that you can burn to a CD-R or put on a GDEMU." },
        };

        public void OpenRunPreview() => RunBuild(Modes.Where(m => On.Contains(m.Id)).ToList(), true);
        void RunBuild(List<Mode> ticked, bool preview = false)
        {
            var shade = new Border { Background = new SolidColorBrush(Color.FromArgb(225, 0, 0, 0)) };
            var p = new StackPanel();
            var title = new TextBlock { Text = "BUILDING YOUR DISC", FontFamily = Ui.Display, FontSize = 26, Foreground = Ui.B(Blood) };
            p.Children.Add(title);
            var now = Ui.T("Starting…", 14.5, Cream); now.Margin = new Thickness(0, 14, 0, 10); p.Children.Add(now);
            // the bar: a thin cream line over a dark one, as on the main window, and the percentage beside it
            var barRow = new Grid(); barRow.ColumnDefinitions.Add(new ColumnDefinition()); barRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(46) });
            var track = new Grid { Height = 6, VerticalAlignment = VerticalAlignment.Center };
            track.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(0, GridUnitType.Star) }); track.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            var back = new Border { CornerRadius = new CornerRadius(3), Background = Ui.B(Ui.Hex("#2A2420")) }; Grid.SetColumnSpan(back, 2); track.Children.Add(back);
            track.Children.Add(new Border { CornerRadius = new CornerRadius(3), Background = Ui.B(Cream) });
            barRow.Children.Add(track);
            var pct = Ui.T("0%", 12.5, Ui.Soft); pct.HorizontalAlignment = HorizontalAlignment.Right; pct.VerticalAlignment = VerticalAlignment.Center; Grid.SetColumn(pct, 1); barRow.Children.Add(pct);
            p.Children.Add(barRow);
            void SetBar(double f)
            {
                f = Math.Max(0, Math.Min(1, f));
                track.ColumnDefinitions[0].Width = new GridLength(f, GridUnitType.Star); track.ColumnDefinitions[1].Width = new GridLength(1 - f, GridUnitType.Star);
                pct.Text = $"{(int)(f * 100)}%";
            }
            var detail = Ui.T("", 12.5, Ui.Soft); detail.Margin = new Thickness(0, 10, 0, 0);
            p.Children.Add(detail);
            var time = Ui.T("", 12, Ui.Dim); time.Margin = new Thickness(0, 4, 0, 0); p.Children.Add(time);
            var row = new StackPanel { Margin = new Thickness(0, 18, 0, 0) };
            p.Children.Add(row);
            shade.Child = Box(p, 560);
            layers.Children.Add(shade);
            Action close = () => layers.Children.Remove(shade);
            var cancel = new System.Threading.CancellationTokenSource();
            var stop = Btn("Cancel", () => { cancel.Cancel(); now.Text = "Stopping…"; }); stop.HorizontalAlignment = HorizontalAlignment.Left;
            row.Children.Add(stop);
            if (preview)
            {
                now.Text = "Making the Director's Cut rooms…"; SetBar(.31); detail.Text = Explain["Making the Director's Cut rooms"]; time.Text = "3:42 so far";
                return;
            }

            var b = new Builder { Games = Sources.Where(s => s.Have && (!Demo || DemoGames.Contains(s.Id))).ToDictionary(s => s.Id, s => s.Path), Modes = ticked.Select(m => m.Id).ToList(), Output = output, Stop = cancel.Token,
                Mods = UsedMods(ticked) };
            var started = DateTime.Now;
            // the clock keeps going between messages, so a long step still shows it is alive
            var clock = new System.Windows.Threading.DispatcherTimer { Interval = TimeSpan.FromSeconds(1) };
            clock.Tick += (s, e) => { var gone = DateTime.Now - started; time.Text = $"{(int)gone.TotalMinutes}:{gone.Seconds:00} so far"; };
            clock.Start();
            b.Progress = (f, what) => Dispatcher.BeginInvoke(() =>
            {
                SetBar(f); now.Text = what + "…";
                detail.Text = Explain.TryGetValue(what, out var say) ? say : "";
            });
            System.Threading.Tasks.Task.Run(() =>
            {
                string error = null;
                try { b.Run(); }
                catch (OperationCanceledException) { error = "Stopped. Nothing was saved."; }
                catch (BuildError e) { error = e.Message; }
                catch (Exception e) { error = "Something went wrong: " + e.Message + "\nThe details are in \"" + b.LogFile + "\"."; }
                Dispatcher.BeginInvoke(() =>
                {
                    clock.Stop();
                    row.Children.Clear();
                    var gone = DateTime.Now - started;
                    if (error == null)
                    {
                        SetBar(1); detail.Text = "";
                        title.Text = "YOUR DISC IS READY";
                        now.Text = output;
                        time.Text = $"{new FileInfo(output).Length / 1048576} MB, made in {(int)gone.TotalMinutes}:{gone.Seconds:00}. Burn it to a CD-R, or copy it to a GDEMU or SD card.";
                        time.Foreground = Ui.B(Ui.Soft); time.FontSize = 13;
                        var show = Btn("Show in folder", () => Process.Start("explorer.exe", "/select,\"" + output + "\""), true);
                        row.Children.Add(show);
                    }
                    else
                    {
                        title.Text = "THE BUILD STOPPED";
                        now.Text = error; now.Foreground = Ui.B(Ui.Hex("#FF8F86"));
                        var log = Btn("Open the details", () => Process.Start(new ProcessStartInfo(b.LogFile) { UseShellExecute = true }), true);
                        row.Children.Add(log);
                    }
                    var done = Btn("Close", close); done.HorizontalAlignment = HorizontalAlignment.Left; done.Margin = new Thickness(0, 10, 0, 0);
                    row.Children.Add(done);
                });
            });
        }
    }

    static class Program
    {
        [STAThread]
        static void Main(string[] args)
        {
            // the one-file program unpacks its helper files in the background on first run
            System.Threading.Tasks.Task.Run(() => { try { var _ = Builder.App; } catch { } });
            // for checking: "Disc Builder.exe --scan FOLDER OUT.txt" writes what it finds there and stops
            if (args.Length == 3 && args[0] == "--scan")
            {
                var t = DateTime.Now;
                var lines = Identify.Scan(args[1]).Select(f => $"{f.Slot}	{(f.Ok ? "OK" : "WRONG")}	{f.Label}	{f.Problem}	{f.Path}").ToList();
                foreach (var (mf, at) in Mods.Scan(new[] { args[1] })) lines.Add($"mod	{Mods.Of(mf).Id}	{mf.Disc}	{at}");
                lines.Add($"{(DateTime.Now - t).TotalSeconds:F1} s");
                File.WriteAllLines(args[2], lines);
                return;
            }
            // for checking: --iso GOG_USA OVERRIDES_USA IP.BIN 1ST_READ.BIN OUT.iso, the same image build_live.sh makes
            if (args.Length == 6 && args[0] == "--iso")
            {
                var iso = new Iso();
                iso.Add("1ST_READ.BIN", args[4]);
                foreach (var folder in new[] { "Data", "Effspr", "Enemy", "Item_m1", "Item_m2", "Movie", "Objspr", "Players", "Sound",
                                               "Stage1", "Stage2", "Stage3", "Stage4", "Stage5", "Stage6", "Stage7", "Voice" })
                    iso.AddTree("USA/" + folder, Path.Combine(args[1], folder));
                iso.AddTree("USA", args[2]);
                var t = DateTime.Now;
                iso.Write(args[3], args[5]);
                File.WriteAllText(args[5] + ".txt", $"{(DateTime.Now - t).TotalSeconds:F1} s");
                return;
            }
            // for checking: --build orig,arr OUT.cdi builds with the saved games, no window; the log is the usual one
            if (args.Length == 3 && args[0] == "--build")
            {
                var saved = Saved.Load();
                foreach (var kv in saved?.Mods ?? new Dictionary<string, string>())
                {
                    var mf = Mods.All.SelectMany(m => m.Files).FirstOrDefault(f => f.Disc == kv.Key);
                    if (mf != null) Mods.Of(mf).Found[mf.Disc] = kv.Value;
                }
                var modes = args[1].Split(',').ToList();
                var games = (saved?.Games ?? new Dictionary<string, string>()).Where(kv => !MainWindow.Demo || MainWindow.DemoGames.Contains(kv.Key)).ToDictionary(kv => kv.Key, kv => kv.Value);
                var b = new Builder { Games = games, Modes = modes, Output = args[2],
                    Mods = MainWindow.Demo ? new List<Mod>() : Mods.All.Where(m => m.Have && (!m.Costume || modes.Contains("cos"))).ToList() };
                var t = DateTime.Now;
                b.Progress = (f, what) => { };
                try { b.Run(); File.AppendAllText(b.LogFile, $"OK {(DateTime.Now - t).TotalSeconds:F0} s{Environment.NewLine}"); }
                catch (Exception e) { File.AppendAllText(b.LogFile, "ERROR " + e.Message + Environment.NewLine); }
                return;
            }
            var app = new Application();       // first: the window's pictures are read from the program (pack URIs)
            var w = new MainWindow();
            // for checking the panels' look: --panel versions | build
            // for checking the look: --snap PANEL OUT.png draws the window (with that panel open, or "main") to a picture and closes
            if (args.Length == 3 && args[0] == "--snap")
            {
                w.Loaded += (s, e) =>
                {
                    if (args[1] == "versions") w.OpenVersions(); else if (args[1] == "mods") w.OpenMods(); else if (args[1] == "build") w.OpenBuild(); else if (args[1] == "running") w.OpenRunPreview();
                    w.Dispatcher.BeginInvoke(new Action(() =>
                    {
                        var el = (FrameworkElement)w.Content;
                        var bmp = new System.Windows.Media.Imaging.RenderTargetBitmap((int)el.ActualWidth, (int)el.ActualHeight, 96, 96, PixelFormats.Pbgra32);
                        bmp.Render(el);
                        var enc = new System.Windows.Media.Imaging.PngBitmapEncoder();
                        enc.Frames.Add(System.Windows.Media.Imaging.BitmapFrame.Create(bmp));
                        using (var f = File.Create(args[2])) enc.Save(f);
                        w.Close();
                    }), System.Windows.Threading.DispatcherPriority.ApplicationIdle);
                };
            }
            if (args.Length == 2 && args[0] == "--panel") w.Loaded += (s, e) => { if (args[1] == "versions") w.OpenVersions(); else if (args[1] == "mods") w.OpenMods(); else w.OpenBuild(); };
            app.Run(w);
        }
    }
}
