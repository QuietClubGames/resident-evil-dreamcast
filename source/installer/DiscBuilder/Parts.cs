// The Disc Builder's pieces: the game and mode records, the look (colours, type, buttons) and the
// picture of the disc.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace DiscBuilder
{
    class Source
    {
        public string Id, Name, Short, What, Filter, Path, Label, Problem, BadPath; public bool Required, Folder;
        public bool Have => !string.IsNullOrEmpty(Path);
    }
    class Mode
    {
        public string Id, Name, Desc, Group; public int Mb; public Color Colour; public string[] Needs, AnyOf = new string[0]; public bool Wip, Locked;
    }

    static class Ui
    {
        public static readonly Color Bg = Hex("#0E0D0B"), Panel = Hex("#191713"), Edge = Hex("#2E2A23"), Ink = Hex("#EFE6D2"),
            Soft = Hex("#B8AD97"), Dim = Hex("#8A8070"), Red = Hex("#C4271F"), Ochre = Hex("#D0A24A"), Green = Hex("#8FD3B5"), Over = Hex("#E8A13A");
        public static readonly FontFamily Display = new FontFamily("Bahnschrift SemiBold Condensed, Bahnschrift, Segoe UI");
        public static readonly FontFamily Body = new FontFamily("Segoe UI");
        public static Color Hex(string h) => (Color)ColorConverter.ConvertFromString(h);
        public static SolidColorBrush B(Color c) => new SolidColorBrush(c);
        public static TextBlock T(string s, double size, Color c, bool bold = false, FontFamily f = null) =>
            new TextBlock { Text = s, FontSize = size, Foreground = B(c), FontWeight = bold ? FontWeights.SemiBold : FontWeights.Normal,
                FontFamily = f ?? Body, TextWrapping = TextWrapping.Wrap };
        public static TextBlock Line(string s, double size, Color c, bool bold = false) { var t = T(s, size, c, bold); t.TextWrapping = TextWrapping.NoWrap; t.TextTrimming = TextTrimming.CharacterEllipsis; return t; }
        // A flat button of our own look: a rounded box that lights its edge on hover.
        public static Border Button(string text, Action click, bool primary = false, double size = 15)
        {
            var b = new Border { CornerRadius = new CornerRadius(8), Padding = primary ? new Thickness(26, 13, 26, 13) : new Thickness(12, 7, 12, 7),
                Background = B(primary ? Red : Panel), BorderBrush = B(primary ? Red : Edge), BorderThickness = new Thickness(1), Cursor = Cursors.Hand,
                Child = T(text, primary ? 18 : size, Ink, true), Focusable = true };
            ((TextBlock)b.Child).HorizontalAlignment = HorizontalAlignment.Center;
            b.MouseEnter += (s, e) => { if (!primary) b.BorderBrush = B(Soft); };
            b.MouseLeave += (s, e) => { if (!primary) b.BorderBrush = B((Color)(b.Tag ?? Edge)); };
            b.MouseLeftButtonUp += (s, e) => click();
            b.KeyDown += (s, e) => { if (e.Key == Key.Enter || e.Key == Key.Space) click(); };
            return b;
        }
        public static StackPanel Heading(string step, string title, string hint)
        {
            var p = new StackPanel { Margin = new Thickness(0, 0, 0, 12) };
            var row = new StackPanel { Orientation = Orientation.Horizontal };
            row.Children.Add(new Border { Width = 28, Height = 28, CornerRadius = new CornerRadius(14), Background = B(Red), Margin = new Thickness(0, 0, 10, 0),
                VerticalAlignment = VerticalAlignment.Center, Child = new TextBlock { Text = step, FontSize = 16, FontWeight = FontWeights.Bold, Foreground = B(Ink),
                HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center, FontFamily = Display } });
            row.Children.Add(T(title, 28, Ink, true, Display));
            p.Children.Add(row);
            var h = T(hint, 13.5, Soft); h.Margin = new Thickness(0, 3, 0, 0); p.Children.Add(h);
            return p;
        }
    }

    // The picture: a CD-R seen from above, a coloured ring for each mode. While it fits, the whole
    // disc is the CD-R. Over it, the disc grows to hold everything and the part past the CD-R's
    // edge is shown hatched in amber beyond a marked line.
    class DiscView : FrameworkElement
    {
        public List<Mode> On = new List<Mode>(); public const int CdMb = 703;
        protected override void OnRender(DrawingContext dc)
        {
            double W = ActualWidth, H = ActualHeight, cx = W / 2, cy = H / 2, R = Math.Min(W, H) / 2 - 4;
            if (R < 20) return;
            int total = On.Sum(m => m.Mb);
            bool over = total > CdMb;
            double scale = over ? total * 1.06 : CdMb;
            double rIn = R * .36, band = R * .5, rMid = rIn + band / 2 + R * .06, sw = band * .82;
            var disc = new RadialGradientBrush(Ui.Hex("#2B2822"), Ui.Hex("#121110")) { GradientOrigin = new Point(.4, .35) };
            dc.DrawEllipse(disc, new Pen(Ui.B(Ui.Hex("#3A352C")), 1), new Point(cx, cy), R, R);
            var groove = new Pen(new SolidColorBrush(Color.FromArgb(60, 0, 0, 0)), .6);
            for (int i = 0; i < 14; i++) { double r = rIn + R * .04 + i * band / 14; dc.DrawEllipse(null, groove, new Point(cx, cy), r, r); }
            double a = 0, edge = CdMb / scale * Math.PI * 2;
            foreach (var m in On)
            {
                double a1 = a + Math.Min(m.Mb, scale) / scale * Math.PI * 2, cut = Math.Min(a1, edge);
                if (cut > a) Arc(dc, cx, cy, rMid, a, cut, new Pen(Ui.B(m.Colour), sw));
                if (a1 > cut) Arc(dc, cx, cy, rMid, Math.Max(a, cut), a1, new Pen(new SolidColorBrush(Color.FromArgb(110, m.Colour.R, m.Colour.G, m.Colour.B)), sw));
                a = a1;
            }
            if (over)
            {
                // the part past a CD-R: hatched in amber, the edge marked
                var hatch = new DrawingBrush(new GeometryDrawing(null, new Pen(Ui.B(Ui.Over), 2), Geometry.Parse("M0,8 L8,0"))) { TileMode = TileMode.Tile, Viewport = new Rect(0, 0, 8, 8), ViewportUnits = BrushMappingMode.Absolute };
                Arc(dc, cx, cy, rMid, edge, a, new Pen(hatch, sw));
                Arc(dc, cx, cy, R - 3, edge, a, new Pen(Ui.B(Ui.Over), 4));
                var p1 = P(cx, cy, rIn + R * .02, edge); var p2 = P(cx, cy, R - 1, edge);
                dc.DrawLine(new Pen(Ui.B(Ui.Ink), 2.5) { DashStyle = new DashStyle(new double[] { 2, 1.6 }, 0) }, p1, p2);
                var lbl = P(cx, cy, R + 2, edge);
                Text(dc, "CD-R full", 13, Ui.Ink, new Point(lbl.X - 30, lbl.Y - 22), false);
            }
            var shine = new LinearGradientBrush(Color.FromArgb(40, 255, 255, 255), Color.FromArgb(0, 255, 255, 255), 45);
            dc.DrawEllipse(shine, null, new Point(cx, cy), R, R);
            dc.DrawEllipse(Ui.B(Ui.Bg), new Pen(Ui.B(Ui.Hex("#3A352C")), 1), new Point(cx, cy), rIn, rIn);
            dc.DrawEllipse(Ui.B(Ui.Hex("#1C1A16")), new Pen(Ui.B(Ui.Hex("#3A352C")), 1), new Point(cx, cy), rIn * .32, rIn * .32);
            Text(dc, total.ToString(), rIn * .42, over ? Ui.Over : Ui.Ink, new Point(cx, cy - rIn * .78), true, Ui.Display);
            Text(dc, "MB of " + CdMb, 13, Ui.Soft, new Point(cx, cy + rIn * .48), true);
        }
        static Point P(double cx, double cy, double r, double a) => new Point(cx + r * Math.Sin(a), cy - r * Math.Cos(a));
        static void Arc(DrawingContext dc, double cx, double cy, double r, double a0, double a1, Pen pen)
        {
            if (a1 <= a0) return;
            if (a1 - a0 >= Math.PI * 2 - 1e-3) { dc.DrawEllipse(null, pen, new Point(cx, cy), r, r); return; }
            var g = new StreamGeometry();
            using (var c = g.Open()) { c.BeginFigure(P(cx, cy, r, a0), false, false); c.ArcTo(P(cx, cy, r, a1), new Size(r, r), 0, a1 - a0 > Math.PI, SweepDirection.Clockwise, true, false); }
            dc.DrawGeometry(null, pen, g);
        }
        void Text(DrawingContext dc, string s, double size, Color c, Point at, bool centre, FontFamily f = null)
        {
            var ft = new FormattedText(s, CultureInfo.CurrentUICulture, FlowDirection.LeftToRight, new Typeface(f ?? Ui.Body, FontStyles.Normal, FontWeights.SemiBold, FontStretches.Normal),
                size, Ui.B(c), VisualTreeHelper.GetDpi(this).PixelsPerDip);
            dc.DrawText(ft, centre ? new Point(at.X - ft.Width / 2, at.Y) : at);
        }
    }
}
