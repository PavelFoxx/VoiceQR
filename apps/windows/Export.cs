using System.Printing;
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
        int side = symbol.Image.PixelWidth, pitch = symbol.Pitch, count = side / pitch;
        var pixels = new byte[side * side * 4];
        symbol.Image.CopyPixels(pixels, side * 4, 0);
        int Rgb(int x, int y) => BitConverter.ToInt32(pixels, ((y * pitch + pitch / 2) * side + x * pitch + pitch / 2) * 4) & 0xFFFFFF;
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

    public static void Pdf(string path, Symbol[] symbols, Preview preview, double cm, string title)
    {
        using var pdf = new PdfDocument();
        pdf.Info.Title = title;
        double side = cm * 72 / 2.54;
        var head = new XFont("Segoe UI", 19, XFontStyleEx.Bold);
        var text = new XFont("Segoe UI", 11);
        for (int i = 0; i < symbols.Length; i++)
        {
            var page = pdf.AddPage();
            page.Size = PdfSharp.PageSize.A4;
            using var draw = XGraphics.FromPdfPage(page);
            draw.DrawString(title, head, XBrushes.Black, 38, 60);
            draw.DrawString(Details(preview, cm, i, symbols.Length), text, XBrushes.Black, 38, 85);
            using var stream = new MemoryStream(symbols[i].Png, 0, symbols[i].Png.Length, false, true);
            using var img = XImage.FromStream(stream);
            img.Interpolate = false;
            draw.DrawImage(img, (page.Width.Point - side) / 2, (page.Height.Point - side) / 2, side, side);
            draw.DrawString("VoiceQR Studio", text, XBrushes.SlateGray, 38, page.Height.Point - 42);
        }
        pdf.Save(path);
    }

    public static void Print(Symbol[] symbols, Preview preview, double cm, string title)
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
            var img = new Image { Width = side, Height = side, Source = symbols[i].Image, Stretch = Stretch.Fill };
            RenderOptions.SetBitmapScalingMode(img, BitmapScalingMode.NearestNeighbor);
            Add(img, (width - side) / 2, (height - side) / 2);
            var content = new PageContent();
            ((IAddChild)content).AddChild(page);
            doc.Pages.Add(content);
        }
        dialog.PrintDocument(doc.DocumentPaginator, title);
    }
}
