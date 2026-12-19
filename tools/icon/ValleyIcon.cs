// Rimegate Valley's editable vector drawing on a 512-unit canvas.
using System.Drawing;
using System.Drawing.Drawing2D;

public static class ValleyIcon
{
    private static Color Ink(int rgb) { return Color.FromArgb(255, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }
    private static PointF P(float x, float y) { return new PointF(x, y); }

    private static void Fill(Graphics g, int rgb, params PointF[] points)
    {
        using (var brush = new SolidBrush(Ink(rgb))) g.FillPolygon(brush, points);
    }

    private static void Ellipse(Graphics g, Color color, float x, float y, float size)
    {
        using (var brush = new SolidBrush(color)) g.FillEllipse(brush, x, y, size, size);
    }

    private static void Line(Graphics g, int rgb, float width, params PointF[] points)
    {
        using (var pen = new Pen(Ink(rgb), width))
        {
            pen.LineJoin = LineJoin.Round;
            pen.StartCap = pen.EndCap = LineCap.Round;
            g.DrawLines(pen, points);
        }
    }

    private static void Snowflake(Graphics g, float x, float y)
    {
        Ellipse(g, Color.FromArgb(34, 165, 228, 255), x - 51, y - 51, 102);
        var saved = g.Save();
        g.TranslateTransform(x, y);
        for (int arm = 0; arm < 6; ++arm)
        {
            Line(g, 0xe8faff, 7, P(0, 0), P(0, -35));
            Line(g, 0xe8faff, 5, P(-10, -27), P(0, -17), P(10, -27));
            g.RotateTransform(60);
        }
        g.Restore(saved);
    }

    private static void Mountains(Graphics g)
    {
        Fill(g, 0x527f9c, P(24, 303), P(136, 134), P(251, 255), P(275, 328));
        Fill(g, 0x385d7d, P(136, 134), P(169, 220), P(227, 272), P(251, 255));
        Fill(g, 0xe0f5ff, P(78, 221), P(136, 134), P(211, 213), P(181, 206),
             P(166, 218), P(139, 191), P(118, 209), P(108, 203));
        Fill(g, 0x9cc6dc, P(136, 134), P(211, 213), P(181, 206), P(166, 218));

        Fill(g, 0x668eab, P(217, 329), P(369, 137), P(489, 289), P(489, 346));
        Fill(g, 0x3a6282, P(369, 137), P(489, 289), P(489, 346), P(430, 274));
        Fill(g, 0xe5f6ff, P(305, 218), P(369, 137), P(434, 220), P(399, 208),
             P(383, 220), P(363, 188), P(339, 208), P(330, 203));
        Fill(g, 0x9cc6dc, P(369, 137), P(434, 220), P(399, 208), P(383, 220));

        Fill(g, 0xb1d8e8, P(24, 273), P(92, 278), P(190, 327), P(243, 347), P(24, 378));
        Fill(g, 0xa3cde0, P(488, 266), P(410, 281), P(322, 324), P(269, 347), P(488, 375));
    }

    private static void Gatehouse(Graphics g)
    {
        PointF[] keep = {
            P(155, 354), P(155, 229), P(159, 229), P(159, 214), P(174, 214), P(174, 226),
            P(185, 226), P(185, 214), P(199, 214), P(199, 226), P(210, 226), P(210, 214),
            P(223, 214), P(223, 250), P(237, 250), P(237, 242), P(249, 242), P(249, 250),
            P(263, 250), P(263, 242), P(275, 242), P(275, 250), P(289, 250), P(289, 214),
            P(302, 214), P(302, 226), P(313, 226), P(313, 214), P(327, 214), P(327, 226),
            P(338, 226), P(338, 214), P(353, 214), P(353, 229), P(357, 229), P(357, 354)
        };
        using (var pen = new Pen(Ink(0x142e48), 12))
        using (var stone = new LinearGradientBrush(new Rectangle(153, 213, 206, 143), Ink(0xa8c4d2), Ink(0x4a6c85), 75f))
        {
            pen.LineJoin = LineJoin.Round;
            g.DrawPolygon(pen, keep);
            g.FillPolygon(stone, keep);
        }

        Line(g, 0xe3f4ff, 7, P(158, 234), P(222, 234));
        Line(g, 0xe3f4ff, 7, P(290, 234), P(354, 234));
        Line(g, 0xc1ddec, 7, P(225, 254), P(287, 254));
        Line(g, 0x53768f, 4, P(221, 244), P(221, 345));
        Line(g, 0x44677f, 4, P(290, 244), P(290, 345));
        using (var arch = new GraphicsPath())
        {
            arch.AddArc(229, 269, 54, 55, 180, 180);
            arch.AddLine(283, 296.5f, 283, 354);
            arch.AddLine(283, 354, 229, 354);
            arch.CloseFigure();
            using (var brush = new SolidBrush(Ink(0x102940))) g.FillPath(brush, arch);
            using (var pen = new Pen(Ink(0xc4dbe7), 6)) g.DrawPath(pen, arch);
        }
        Line(g, 0x3b596c, 6, P(169, 258), P(208, 258));
        Line(g, 0x3b596c, 6, P(304, 258), P(343, 258));
        Fill(g, 0x1a5279, P(172, 258), P(205, 258), P(205, 310), P(189, 321), P(172, 310));
        Fill(g, 0x69caff, P(177, 261), P(200, 261), P(200, 305), P(189, 313), P(177, 305));
        Fill(g, 0x7a313e, P(307, 258), P(340, 258), P(340, 310), P(323, 321), P(307, 310));
        Fill(g, 0xf47a77, P(312, 261), P(335, 261), P(335, 305), P(323, 313), P(312, 305));
        Ellipse(g, Ink(0xffcf87), 211, 300, 11);
        Ellipse(g, Ink(0xffcf87), 290, 300, 11);
    }

    private static void Foreground(Graphics g)
    {
        using (var snow = new GraphicsPath())
        {
            snow.AddBezier(P(21, 375), P(132, 328), P(189, 350), P(256, 350));
            snow.AddBezier(P(256, 350), P(327, 350), P(399, 325), P(492, 375));
            snow.AddLine(492, 375, 492, 492);
            snow.AddLine(492, 492, 21, 492);
            snow.CloseFigure();
            using (var brush = new LinearGradientBrush(new Rectangle(21, 339, 471, 153), Ink(0xf4fbff), Ink(0x91bfd8), 90f))
                g.FillPath(brush, snow);
        }
        using (var stream = new GraphicsPath())
        {
            stream.AddBezier(P(248, 348), P(251, 395), P(187, 427), P(226, 490));
            stream.AddLine(226, 490, 319, 490);
            stream.AddBezier(P(319, 490), P(262, 429), P(299, 403), P(264, 348));
            stream.CloseFigure();
            using (var brush = new LinearGradientBrush(new Rectangle(215, 349, 106, 140), Ink(0x30759b), Ink(0x54a1bd), 90f))
                g.FillPath(brush, stream);
        }
        Line(g, 0xd7f0ff, 5, P(252, 371), P(245, 391), P(225, 418), P(222, 434));
        Fir(g, 114, 380);
        Fir(g, 391, 380);
    }

    private static void Fir(Graphics g, float x, float y)
    {
        Fill(g, 0x2a596d, P(x, y - 65), P(x + 17, y - 39), P(x + 10, y - 39),
             P(x + 25, y - 19), P(x + 15, y - 19), P(x + 30, y), P(x - 30, y),
             P(x - 15, y - 19), P(x - 25, y - 19), P(x - 10, y - 39), P(x - 17, y - 39));
        Fill(g, 0xdceff8, P(x, y - 65), P(x + 12, y - 46), P(x + 1, y - 48), P(x - 13, y - 45));
    }

    private static void Draw(Graphics g)
    {
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.PixelOffsetMode = PixelOffsetMode.HighQuality;
        g.CompositingQuality = CompositingQuality.HighQuality;

        Ellipse(g, Color.FromArgb(88, 12, 24, 37), 11, 18, 490);
        using (var rim = new LinearGradientBrush(new Rectangle(11, 10, 490, 490), Ink(0xe0faff), Ink(0x487ca7), 66f))
            g.FillEllipse(rim, 11, 10, 490, 490);
        using (var pen = new Pen(Ink(0x2c4f70), 5)) g.DrawEllipse(pen, 15, 14, 482, 482);
        using (var pen = new Pen(Ink(0xb7dded), 4)) g.DrawEllipse(pen, 25, 24, 462, 462);
        Ellipse(g, Ink(0x1d3f60), 33, 32, 446);

        using (var scene = new GraphicsPath())
        {
            scene.AddEllipse(39, 38, 434, 434);
            var saved = g.Save();
            g.SetClip(scene);
            using (var sky = new LinearGradientBrush(new Rectangle(39, 38, 434, 434), Ink(0x152e51), Ink(0x73adc6), 90f))
                g.FillRectangle(sky, 39, 38, 434, 434);
            Snowflake(g, 256, 111);
            Ellipse(g, Ink(0xd2ebf7), 173, 103, 9);
            Ellipse(g, Ink(0xb6d7e9), 326, 107, 7);
            Ellipse(g, Ink(0xd2ebf7), 307, 166, 10);
            Ellipse(g, Ink(0xd2ebf7), 205, 154, 6);
            Mountains(g);
            Gatehouse(g);
            Foreground(g);
            g.Restore(saved);
        }
        using (var pen = new Pen(Ink(0x82b2cc), 3)) g.DrawEllipse(pen, 39, 38, 434, 434);
    }

    public static void Generate(string iconPath, string previewPath)
    {
        VectorIcon.Generate(iconPath, previewPath, Draw);
    }
}
