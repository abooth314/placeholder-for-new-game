// A resolution-independent drawing recipe for the prototype's Windows icon.
// Coordinates live on a 512-unit canvas; all curves and shapes are drawn by
// GDI+ before being rasterized. There are no external art inputs.
using System.Drawing;
using System.Drawing.Drawing2D;

public static class PrototypeIcon
{
    private static Color C(int r, int g, int b) { return Color.FromArgb(r, g, b); }
    private static Color C(int a, int r, int g, int b) { return Color.FromArgb(a, r, g, b); }
    private static PointF P(float x, float y) { return new PointF(x, y); }

    private static void Fill(Graphics g, Color color, GraphicsPath path)
    {
        using (var brush = new SolidBrush(color)) g.FillPath(brush, path);
    }

    private static void Stroke(Graphics g, Color color, float width, GraphicsPath path)
    {
        using (var pen = new Pen(color, width))
        {
            pen.LineJoin = LineJoin.Round;
            pen.StartCap = pen.EndCap = LineCap.Round;
            g.DrawPath(pen, path);
        }
    }

    private static void Ellipse(Graphics g, Color color, float x, float y, float w, float h)
    {
        using (var brush = new SolidBrush(color)) g.FillEllipse(brush, x, y, w, h);
    }

    private static void Ring(Graphics g, Color color, float width, float x, float y, float size)
    {
        using (var pen = new Pen(color, width)) g.DrawEllipse(pen, x, y, size, size);
    }

    private static GraphicsPath Polygon(params PointF[] points)
    {
        var path = new GraphicsPath();
        path.AddPolygon(points);
        return path;
    }

    private static void Star(Graphics g, float x, float y, float radius, Color color)
    {
        using (var path = Polygon(P(x, y - radius), P(x + radius * .20f, y - radius * .20f),
                                  P(x + radius, y), P(x + radius * .20f, y + radius * .20f),
                                  P(x, y + radius), P(x - radius * .20f, y + radius * .20f),
                                  P(x - radius, y), P(x - radius * .20f, y - radius * .20f)))
            Fill(g, color, path);
    }

    private static void Diamond(Graphics g, float x, float y, float radius, Color color)
    {
        using (var path = Polygon(P(x, y - radius), P(x + radius, y),
                                  P(x, y + radius), P(x - radius, y)))
        {
            Fill(g, C(230, 13, 33, 29), path);
            Stroke(g, C(220, 13, 33, 29), 4, path);
            Fill(g, color, path);
        }
    }

    private static void Draw(Graphics g)
    {
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.PixelOffsetMode = PixelOffsetMode.HighQuality;
        g.CompositingQuality = CompositingQuality.HighQuality;

        // A warm metal medallion gives the icon a clear silhouette on light and
        // dark desktops. Outside the disk remains genuinely transparent.
        Ellipse(g, C(75, 0, 0, 0), 13, 19, 486, 486);
        using (var rim = new LinearGradientBrush(new RectangleF(11, 10, 490, 490),
                                                 C(245, 225, 160), C(122, 88, 43), 55f))
            g.FillEllipse(rim, 11, 10, 490, 490);
        Ring(g, C(107, 72, 32), 5, 14, 13, 484);
        Ring(g, C(249, 229, 162), 3, 22, 21, 468);
        Ellipse(g, C(11, 26, 24), 31, 30, 450, 450);

        using (var inner = new GraphicsPath())
        {
            inner.AddEllipse(40, 39, 432, 432);
            var saved = g.Save();
            g.SetClip(inner);

            // Atmospheric sky, with a stylized setting sun behind the keep.
            using (var sky = new LinearGradientBrush(new RectangleF(40, 39, 432, 432),
                                                     C(17, 53, 60), C(48, 88, 84), 90f))
                g.FillRectangle(sky, 40, 39, 432, 432);
            Ellipse(g, C(35, 229, 189, 107), 156, 71, 200, 200);
            Ellipse(g, C(220, 200, 152, 75), 170, 85, 172, 172);
            Ellipse(g, C(255, 221, 177, 93), 179, 94, 154, 154);
            Star(g, 113, 162, 10, C(220, 231, 211, 153));
            Star(g, 392, 127, 8, C(200, 231, 211, 153));
            Star(g, 372, 211, 5, C(190, 231, 211, 153));

            // Flag and castle use broad shapes so the silhouette survives at
            // the 16- and 32-pixel sizes used by the Windows shell.
            using (var mast = new Pen(C(240, 217, 162), 5))
            {
                mast.StartCap = mast.EndCap = LineCap.Round;
                g.DrawLine(mast, 256, 108, 256, 159);
            }
            using (var flag = new GraphicsPath())
            {
                flag.AddBezier(P(258, 111), P(279, 101), P(289, 115), P(306, 107));
                flag.AddLine(306, 107, 306, 128);
                flag.AddBezier(P(306, 128), P(290, 137), P(277, 121), P(258, 133));
                flag.CloseFigure();
                Fill(g, C(164, 67, 54), flag);
                Stroke(g, C(41, 49, 38), 3, flag);
            }
            using (var castle = Polygon(
                P(142, 308), P(142, 226), P(151, 226), P(151, 209),
                P(165, 209), P(165, 223), P(179, 223), P(179, 209),
                P(193, 209), P(193, 223), P(207, 223), P(207, 174),
                P(217, 174), P(217, 156), P(233, 156), P(233, 171),
                P(246, 171), P(246, 156), P(266, 156), P(266, 171),
                P(279, 171), P(279, 156), P(295, 156), P(295, 174),
                P(305, 174), P(305, 223), P(319, 223), P(319, 209),
                P(333, 209), P(333, 223), P(347, 223), P(347, 209),
                P(361, 209), P(361, 226), P(370, 226), P(370, 308)))
            {
                Stroke(g, C(17, 37, 35), 10, castle);
                using (var stone = new LinearGradientBrush(new RectangleF(140, 155, 232, 160),
                                                           C(237, 224, 185), C(159, 169, 143), 35f))
                    g.FillPath(stone, castle);
            }
            using (var shade = Polygon(P(281, 181), P(302, 181), P(302, 306), P(281, 306)))
                Fill(g, C(35, 47, 78, 65), shade);
            using (var shade = Polygon(P(343, 229), P(366, 229), P(366, 307), P(343, 307)))
                Fill(g, C(38, 47, 78, 65), shade);
            using (var ink = new Pen(C(100, 75, 94, 75), 3))
            {
                g.DrawLine(ink, 211, 229, 211, 303);
                g.DrawLine(ink, 301, 229, 301, 303);
                g.DrawLine(ink, 144, 260, 207, 260);
                g.DrawLine(ink, 305, 260, 368, 260);
            }
            // Windows and the arched gate read as a recognizable fortress.
            Ellipse(g, C(25, 55, 48), 246, 189, 20, 28);
            using (var gate = new GraphicsPath())
            {
                gate.AddArc(232, 255, 48, 49, 180, 180);
                gate.AddLine(280, 279, 280, 318);
                gate.AddLine(280, 318, 232, 318);
                gate.CloseFigure();
                Fill(g, C(23, 49, 41), gate);
                Stroke(g, C(229, 211, 160), 4, gate);
            }
            using (var slit = new SolidBrush(C(35, 65, 54)))
            {
                g.FillRectangle(slit, 166, 237, 8, 19);
                g.FillRectangle(slit, 338, 237, 8, 19);
            }

            // The convex horizon is a graphic motif: it evokes the rendered
            // world and does not claim to be a physical geodesic diagram.
            using (var world = new GraphicsPath())
            {
                world.AddBezier(P(35, 369), P(91, 326), P(164, 297), P(256, 297));
                world.AddBezier(P(256, 297), P(348, 297), P(421, 326), P(477, 369));
                world.AddLine(477, 369, 477, 490);
                world.AddLine(477, 490, 35, 490);
                world.CloseFigure();
                using (var earth = new LinearGradientBrush(new RectangleF(40, 290, 432, 190),
                                                           C(118, 157, 92), C(29, 72, 49), 90f))
                    g.FillPath(earth, world);
            }
            using (var horizon = new GraphicsPath())
            {
                horizon.AddBezier(P(35, 369), P(91, 326), P(164, 297), P(256, 297));
                horizon.AddBezier(P(256, 297), P(348, 297), P(421, 326), P(477, 369));
                Stroke(g, C(190, 191, 197, 126), 5, horizon);
            }
            // Intersecting, gently curving routes echo the game's four-company
            // battlefield and give the landscape a sense of depth.
            using (var road = new GraphicsPath())
            {
                road.AddBezier(P(93, 445), P(131, 397), P(191, 346), P(242, 310));
                Stroke(g, C(150, 43, 75, 47), 24, road);
                Stroke(g, C(175, 210, 185, 123), 13, road);
            }
            using (var road = new GraphicsPath())
            {
                road.AddBezier(P(419, 445), P(381, 397), P(321, 346), P(270, 310));
                Stroke(g, C(150, 43, 75, 47), 24, road);
                Stroke(g, C(175, 210, 185, 123), 13, road);
            }
            using (var contour = new GraphicsPath())
            {
                contour.AddBezier(P(52, 406), P(148, 369), P(364, 369), P(460, 406));
                Stroke(g, C(75, 230, 229, 163), 3, contour);
            }
            Diamond(g, 143, 378, 9, C(218, 92, 73));
            Diamond(g, 203, 346, 9, C(95, 164, 202));
            Diamond(g, 309, 346, 9, C(127, 196, 131));
            Diamond(g, 369, 378, 9, C(237, 189, 76));
            g.Restore(saved);
        }
        Ring(g, C(207, 173, 100), 3, 39, 38, 434);
        Ring(g, C(93, 62, 34), 2, 35, 34, 442);
    }

    public static void Generate(string iconPath, string previewPath)
    {
        VectorIcon.Generate(iconPath, previewPath, Draw);
    }
}
