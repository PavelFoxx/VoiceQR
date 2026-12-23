using System.Windows;
using System.Windows.Media;

namespace VoiceQR;

public sealed class Waveform : FrameworkElement
{
    static DependencyProperty Field(string name, Type t, object? initial) =>
        DependencyProperty.Register(name, t, typeof(Waveform),
            new FrameworkPropertyMetadata(initial, FrameworkPropertyMetadataOptions.AffectsRender));
    public static readonly DependencyProperty SamplesProperty = Field(nameof(Samples), typeof(double[]), null);
    public static readonly DependencyProperty FractionProperty = Field(nameof(Fraction), typeof(double), 0d);
    public static readonly DependencyProperty LiveProperty = Field(nameof(Live), typeof(bool), false);
    public double[]? Samples { get => (double[]?)GetValue(SamplesProperty); set => SetValue(SamplesProperty, value); }
    public double Fraction { get => (double)GetValue(FractionProperty); set => SetValue(FractionProperty, value); }
    public bool Live { get => (bool)GetValue(LiveProperty); set => SetValue(LiveProperty, value); }
    protected override void OnRender(DrawingContext dc)
    {
        dc.DrawRectangle(Brushes.Transparent, null, new Rect(RenderSize));
        if (Samples is not { Length: > 0 } values || ActualWidth < 1 || ActualHeight < 1) return;
        var normal = (Brush)FindResource("Accent");
        var done = new SolidColorBrush(Color.FromRgb(14, 177, 139));
        var red = new SolidColorBrush(Color.FromRgb(226, 64, 87));
        double step = ActualWidth / values.Length;
        for (int i = 0; i < values.Length; i++)
        {
            double h = Math.Max(2, values[i] * ActualHeight);
            dc.DrawRoundedRectangle(Live ? red : i < values.Length * Fraction ? done : normal, null,
                new Rect(i * step, (ActualHeight - h) / 2, Math.Max(1, step * 0.63), h), 1.4, 1.4);
        }
        if (!Live && Fraction > 0)
            dc.DrawRectangle((Brush)FindResource("Ink"), null, new Rect(ActualWidth * Fraction, 0, 1, ActualHeight));
    }
}
