// Rasterize an editable vector recipe and package the Windows shell sizes.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;

internal static class VectorIcon
{
    private static Bitmap Resize(Bitmap source, int size)
    {
        var result = new Bitmap(size, size, PixelFormat.Format32bppArgb);
        using (var g = Graphics.FromImage(result))
        {
            g.Clear(Color.Transparent);
            g.CompositingMode = CompositingMode.SourceCopy;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.SmoothingMode = SmoothingMode.HighQuality;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.DrawImage(source, new Rectangle(0, 0, size, size),
                        0, 0, source.Width, source.Height, GraphicsUnit.Pixel);
        }
        return result;
    }

    private static byte[] Png(Bitmap bitmap)
    {
        using (var bytes = new MemoryStream())
        {
            bitmap.Save(bytes, ImageFormat.Png);
            return bytes.ToArray();
        }
    }

    private static byte[] Dib(Bitmap bitmap)
    {
        int size = bitmap.Width;
        int maskStride = ((size + 31) / 32) * 4;
        using (var bytes = new MemoryStream())
        using (var writer = new BinaryWriter(bytes))
        {
            // ICO DIBs contain a bottom-up BGRA bitmap and a 1-bit AND mask.
            writer.Write(40); writer.Write(size); writer.Write(size * 2);
            writer.Write((short)1); writer.Write((short)32); writer.Write(0);
            writer.Write(size * size * 4); writer.Write(0); writer.Write(0);
            writer.Write(0); writer.Write(0);
            for (int y = size - 1; y >= 0; --y)
                for (int x = 0; x < size; ++x)
                {
                    Color pixel = bitmap.GetPixel(x, y);
                    writer.Write(pixel.B); writer.Write(pixel.G);
                    writer.Write(pixel.R); writer.Write(pixel.A);
                }
            for (int y = size - 1; y >= 0; --y)
            {
                byte[] row = new byte[maskStride];
                for (int x = 0; x < size; ++x)
                    if (bitmap.GetPixel(x, y).A == 0) row[x / 8] |= (byte)(0x80 >> (x % 8));
                writer.Write(row);
            }
            return bytes.ToArray();
        }
    }

    public static void Generate(string iconPath, string previewPath, Action<Graphics> draw)
    {
        int[] sizes = { 16, 20, 24, 32, 40, 48, 64, 96, 128, 256 };
        var images = new byte[sizes.Length][];
        using (var original = new Bitmap(1024, 1024, PixelFormat.Format32bppArgb))
        {
            using (var g = Graphics.FromImage(original))
            {
                g.Clear(Color.Transparent);
                g.ScaleTransform(2, 2);
                draw(g);
            }
            using (var preview = Resize(original, 512)) preview.Save(previewPath, ImageFormat.Png);
            for (int i = 0; i < sizes.Length; ++i)
                using (var frame = Resize(original, sizes[i]))
                    images[i] = sizes[i] == 256 ? Png(frame) : Dib(frame);
        }
        using (var file = File.Create(iconPath))
        using (var writer = new BinaryWriter(file))
        {
            writer.Write((short)0); writer.Write((short)1); writer.Write((short)sizes.Length);
            int offset = 6 + 16 * sizes.Length;
            for (int i = 0; i < sizes.Length; ++i)
            {
                byte dimension = sizes[i] == 256 ? (byte)0 : (byte)sizes[i];
                writer.Write(dimension); writer.Write(dimension);
                writer.Write((byte)0); writer.Write((byte)0);
                writer.Write((short)1); writer.Write((short)32);
                writer.Write(images[i].Length); writer.Write(offset);
                offset += images[i].Length;
            }
            foreach (byte[] image in images) writer.Write(image);
        }
    }
}
