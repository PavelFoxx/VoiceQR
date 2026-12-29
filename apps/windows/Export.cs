using System.IO.Compression;
using System.Printing;
using System.Runtime.InteropServices;
using System.Windows.Media.Imaging;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Markup;
using System.Windows.Media;
using PdfSharp.Drawing;
using PdfSharp.Pdf;

namespace VoiceQR;

internal static class Export
{
    // One rect per run of adjacent cells. White is the full background, including the quiet zone.
    public static string Svg(Symbol symbol, double cm)
    {
        var (count, colors) = symbol.Modules();
        int Rgb(int x, int y) => colors[y * count + x];
        string size = FormattableString.Invariant($"{cm:0.0}cm");
        var svg = new StringBuilder($"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"{size}\" height=\"{size}\" viewBox=\"0 0 {count} {count}\" shape-rendering=\"crispEdges\"><rect width=\"100%\" height=\"100%\" fill=\"#fff\"/>");
        for (int y = 0; y < count; ++y)
        {
            for (int x = 0; x < count;)
            {
                int color = Rgb(x, y), start = x++;
                while (x < count && Rgb(x, y) == color) ++x;
                if (color != 0xFFFFFF)
                    svg.Append($"<rect x=\"{start}\" y=\"{y}\" width=\"{x - start}\" height=\"1\" fill=\"#{color:X6}\"/>");
            }
        }
        return svg.Append("</svg>").ToString();
    }

    static string Details(Preview preview, double cm, int index, int total)
    {
        var date = DateTimeOffset.FromUnixTimeSeconds(preview.Options.Created).LocalDateTime;
        return $"{date:d}      /      {Studio.Clock(preview.Plan.Seconds)}      /      {cm:0.0} cm" +
            (total == 1 ? "" : $"      /      {index + 1} • {total}");
    }

    // PDFsharp's WPF image loader normally goes through RGB. Supply the four
    // lossless components directly so a RIP never has to guess a separation.
    static PdfDictionary PackedStream(PdfDocument pdf, ReadOnlySpan<byte> data)
    {
        using var buffer = new MemoryStream();
        using (var z = new ZLibStream(buffer, CompressionLevel.Optimal, true)) z.Write(data);
        var obj = new PdfDictionary(pdf);
        obj.Elements.SetName("/Filter", "/FlateDecode");
        obj.CreateStream(buffer.ToArray());
        pdf.Internals.AddObject(obj);
        return obj;
    }

    static void AddCmyk(PdfDocument pdf, PdfPage page, PrintColors inks,
                        Symbol symbol, double cm, PdfDictionary? profile)
    {
        var (width, pixels) = inks.Raster(symbol, cm, 300);
        var image = PackedStream(pdf, MemoryMarshal.AsBytes(pixels.AsSpan()));
        var fields = image.Elements;
        fields.SetName("/Type", "/XObject");
        fields.SetName("/Subtype", "/Image");
        fields.SetInteger("/Width", width);
        fields.SetInteger("/Height", width);
        fields.SetInteger("/BitsPerComponent", 8);
        fields.SetBoolean("/Interpolate", false);
        if (profile == null) fields.SetName("/ColorSpace", "/DeviceCMYK");
        else fields["/ColorSpace"] = new PdfArray(pdf, new PdfName("/ICCBased"), profile.Reference!);

        var objects = page.Resources.Elements.GetDictionary("/XObject");
        if (objects == null)
        {
            objects = new PdfDictionary(pdf);
            page.Resources.Elements["/XObject"] = objects;
        }
        objects.Elements["/VoiceQR"] = image.Reference!;
        double size = cm * 72 / 2.54;
        double x = (page.Width.Point - size) / 2, y = (page.Height.Point - size) / 2;
        string place = FormattableString.Invariant(
            $"q\n{size:F5} 0 0 {size:F5} {x:F5} {y:F5} cm\n/VoiceQR Do\nQ\n");
        page.Contents.AppendContent().CreateStream(Encoding.ASCII.GetBytes(place));
    }

    public static void Pdf(string path, Symbol[] symbols, Preview preview, double cm,
                           string title, PrintColors? inks)
    {
        using var pdf = new PdfDocument();
        pdf.Info.Title = title;
        PdfDictionary? profile = null;
        if (inks != null)
        {
            pdf.Options.ColorMode = PdfColorMode.Cmyk;
            if (inks.Profile is { } bytes)
            {
                profile = PackedStream(pdf, bytes);
                profile.Elements.SetInteger("/N", 4);
                profile.Elements.SetName("/Alternate", "/DeviceCMYK");
            }
        }
        var black = inks == null ? XBrushes.Black : new XSolidBrush(XColor.FromCmyk(0, 0, 0, 1));
        var gray = inks == null ? XBrushes.SlateGray : new XSolidBrush(XColor.FromCmyk(0, 0, 0, .6));
        double side = cm * 72 / 2.54;
        var head = new XFont("Segoe UI", 19, XFontStyleEx.Bold);
        var text = new XFont("Segoe UI", 11);
        for (int i = 0; i < symbols.Length; i++)
        {
            var page = pdf.AddPage();
            page.Size = PdfSharp.PageSize.A4;
            using (var draw = XGraphics.FromPdfPage(page))
            {
                draw.DrawString(title, head, black, 38, 60);
                draw.DrawString(Details(preview, cm, i, symbols.Length), text, black, 38, 85);
                if (inks == null)
                {
                    using var stream = new MemoryStream(symbols[i].Png, 0, symbols[i].Png.Length, false, true);
                    using var img = XImage.FromStream(stream);
                    img.Interpolate = false;
                    draw.DrawImage(img, (page.Width.Point - side) / 2, (page.Height.Point - side) / 2, side, side);
                }
                draw.DrawString("VoiceQR Studio", text, gray, 38, page.Height.Point - 42);
            }
            if (inks != null) AddCmyk(pdf, page, inks, symbols[i], cm, profile);
        }
        pdf.Save(path);
    }

    public static void Tiff(string path, Symbol symbol, double cm, PrintColors inks)
    {
        var encoder = new TiffBitmapEncoder { Compression = TiffCompressOption.Lzw };
        encoder.Frames.Add(inks.Frame(symbol, cm, 300));
        using var buffer = new MemoryStream();
        encoder.Save(buffer);
        using var file = File.Create(path);
        buffer.Position = 0;
        buffer.CopyTo(file);
    }

    public static void Print(Symbol[] symbols, Preview preview, double cm, string title, PrintColors? inks)
    {
        var dialog = new PrintDialog();
        dialog.PrintTicket.PageMediaSize = new PageMediaSize(PageMediaSizeName.ISOA4);
        dialog.PrintTicket.PageOrientation = PageOrientation.Portrait;
        dialog.PrintTicket.OutputColor = OutputColor.Color;
        if (dialog.ShowDialog() != true) return;
        var width = dialog.PrintTicket.PageMediaSize?.Width ?? 21 * 96 / 2.54;
        var height = dialog.PrintTicket.PageMediaSize?.Height ?? 29.7 * 96 / 2.54;
        double side = cm * 96 / 2.54;
        if (Math.Min(width, height) < side || height - side < 255)
            throw new InvalidOperationException("A4 • Portrait");
        var doc = new FixedDocument();
        doc.DocumentPaginator.PageSize = new Size(width, height);
        for (int i = 0; i < symbols.Length; ++i)
        {
            var page = new FixedPage { Width = width, Height = height, Background = Brushes.White };
            void Add(UIElement element, double x, double y)
            {
                FixedPage.SetLeft(element, x);
                FixedPage.SetTop(element, y);
                page.Children.Add(element);
            }
            Add(new TextBlock { Text = title, FontSize = 23, FontWeight = FontWeights.Bold, Foreground = Brushes.Black }, 48, 48);
            Add(new TextBlock { Text = Details(preview, cm, i, symbols.Length), FontSize = 14, Foreground = Brushes.Black }, 48, 88);
            // The Windows print pipeline and driver decide the final device color space.
            var source = inks == null ? symbols[i].Image : inks.Frame(symbols[i], cm, 0);
            var img = new Image { Width = side, Height = side, Source = source, Stretch = Stretch.Fill };
            RenderOptions.SetBitmapScalingMode(img, BitmapScalingMode.NearestNeighbor);
            Add(img, (width - side) / 2, (height - side) / 2);
            var content = new PageContent();
            ((IAddChild)content).AddChild(page);
            doc.Pages.Add(content);
        }
        dialog.PrintDocument(doc.DocumentPaginator, title);
    }
}
