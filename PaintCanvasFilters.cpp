// Filtros de imagem (CPU, sobre QImage) e pré-visualização ao vivo.
//
// Todos os filtros recebem e devolvem QImage::Format_ARGB32_Premultiplied do mesmo tamanho.
// Respeitam a seleção (retangular ou livre) quando aplicados pelo widget.
#include "PaintCanvas.h"

#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {
using Filter = PaintCanvas::Filter;

inline int clamp8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
inline int clamp8f(float v) { return v < 0.f ? 0 : (v > 255.f ? 255 : int(v + 0.5f)); }

QImage straight(const QImage &premul) { return premul.convertToFormat(QImage::Format_ARGB32); }
QImage premul(const QImage &s) { return s.convertToFormat(QImage::Format_ARGB32_Premultiplied); }

// aplica fn(r,g,b) -> (r,g,b) in-place num ARGB32 não pré-multiplicado, preservando o alfa
template <typename Fn>
QImage mapRgb(const QImage &src, Fn fn)
{
    QImage out = straight(src);
    for (int y = 0; y < out.height(); ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            int r = qRed(row[x]), g = qGreen(row[x]), b = qBlue(row[x]);
            fn(r, g, b, x, y);
            row[x] = qRgba(clamp8(r), clamp8(g), clamp8(b), qAlpha(row[x]));
        }
    }
    return premul(out);
}

// ---------------------------------------------------------------- desfoque

void boxLine(const uchar *in, uchar *out, int n, int stride, int r)
{
    const int d = 2 * r + 1;
    int sum[4] = {0, 0, 0, 0};
    auto at = [&](int i) { return in + qBound(0, i, n - 1) * stride; };
    for (int i = -r; i <= r; ++i) {
        const uchar *p = at(i);
        for (int c = 0; c < 4; ++c) sum[c] += p[c];
    }
    for (int x = 0; x < n; ++x) {
        uchar *o = out + x * stride;
        for (int c = 0; c < 4; ++c) o[c] = uchar((sum[c] + d / 2) / d);
        const uchar *a = at(x + r + 1), *b = at(x - r);
        for (int c = 0; c < 4; ++c) sum[c] += a[c] - b[c];
    }
}

// um passe de caixa (horizontal ou vertical) de src para dst, ambos premultiplicados
void boxPass(const QImage &src, QImage &dst, int r, bool horizontal)
{
    const int w = src.width(), h = src.height();
    if (horizontal) {
        for (int y = 0; y < h; ++y) boxLine(src.constScanLine(y), dst.scanLine(y), w, 4, r);
    } else {
        const int bpl = int(src.bytesPerLine());
        for (int x = 0; x < w; ++x) boxLine(src.constBits() + x * 4, dst.bits() + x * 4, h, bpl, r);
    }
}

QImage boxBlur(const QImage &src, int r, int passes = 1)
{
    if (r < 1) return src;
    QImage a = src, b(src.size(), src.format());
    for (int i = 0; i < passes; ++i) {
        boxPass(a, b, r, true);
        boxPass(b, a, r, false);
    }
    return a;
}

QImage gaussianBlur(const QImage &src, qreal sigma)
{
    if (sigma < 0.3) return src;
    const int r = qMax(1, int(std::lround(std::sqrt(sigma * sigma + 0.25) - 0.5)));
    return boxBlur(src, r, 3);                  // 3 passes de caixa aproximam uma gaussiana
}

QImage motionBlur(const QImage &src, int length, qreal angleDeg)
{
    if (length < 2) return src;
    const int w = src.width(), h = src.height();
    const qreal a = qDegreesToRadians(angleDeg);
    const qreal dx = std::cos(a), dy = std::sin(a);
    QImage out(src.size(), src.format());
    const int n = length;
    for (int y = 0; y < h; ++y) {
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            int s[4] = {0, 0, 0, 0};
            for (int i = 0; i < n; ++i) {
                const qreal t = i - (n - 1) / 2.0;
                const int sx = qBound(0, int(std::lround(x + dx * t)), w - 1);
                const int sy = qBound(0, int(std::lround(y + dy * t)), h - 1);
                const QRgb p = reinterpret_cast<const QRgb *>(src.constScanLine(sy))[sx];
                s[0] += qAlpha(p); s[1] += qRed(p); s[2] += qGreen(p); s[3] += qBlue(p);
            }
            o[x] = qRgba(s[1] / n, s[2] / n, s[3] / n, s[0] / n);
        }
    }
    return out;
}

QImage sharpen(const QImage &src, qreal sigma, qreal amount)
{
    const QImage blur = gaussianBlur(src, sigma);
    QImage out(src.size(), src.format());
    for (int y = 0; y < src.height(); ++y) {
        const QRgb *s = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        const QRgb *b = reinterpret_cast<const QRgb *>(blur.constScanLine(y));
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < src.width(); ++x) {
            const int a = qAlpha(s[x]);
            auto ch = [&](int sv, int bv) { return qMin(a, clamp8f(float(sv + amount * (sv - bv)))); };
            o[x] = qRgba(ch(qRed(s[x]), qRed(b[x])), ch(qGreen(s[x]), qGreen(b[x])), ch(qBlue(s[x]), qBlue(b[x])), a);
        }
    }
    return out;
}

QImage median(const QImage &src, int radius)
{
    const int w = src.width(), h = src.height(), r = qBound(1, radius, 2);
    const int n = (2 * r + 1) * (2 * r + 1);
    QImage out(src.size(), src.format());
    int v[4][25];
    for (int y = 0; y < h; ++y) {
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        const QRgb *rows[5];
        for (int j = -r; j <= r; ++j) rows[j + r] = reinterpret_cast<const QRgb *>(src.constScanLine(qBound(0, y + j, h - 1)));
        for (int x = 0; x < w; ++x) {
            int k = 0;
            for (int j = 0; j < 2 * r + 1; ++j)
                for (int i = -r; i <= r; ++i, ++k) {
                    const QRgb p = rows[j][qBound(0, x + i, w - 1)];
                    v[0][k] = qAlpha(p); v[1][k] = qRed(p); v[2][k] = qGreen(p); v[3][k] = qBlue(p);
                }
            int m[4];
            for (int c = 0; c < 4; ++c) {
                std::nth_element(v[c], v[c] + n / 2, v[c] + n);
                m[c] = v[c][n / 2];
            }
            o[x] = qRgba(qMin(m[0], m[1]), qMin(m[0], m[2]), qMin(m[0], m[3]), m[0]);
        }
    }
    return out;
}

// ---------------------------------------------------------------- efeitos

QImage pixelate(const QImage &src, int block)
{
    block = qMax(2, block);
    QImage out(src.size(), src.format());
    for (int by = 0; by < src.height(); by += block)
        for (int bx = 0; bx < src.width(); bx += block) {
            const int x1 = qMin(bx + block, src.width()), y1 = qMin(by + block, src.height());
            qint64 s[4] = {0, 0, 0, 0};
            for (int y = by; y < y1; ++y) {
                const QRgb *row = reinterpret_cast<const QRgb *>(src.constScanLine(y));
                for (int x = bx; x < x1; ++x) { s[0] += qAlpha(row[x]); s[1] += qRed(row[x]); s[2] += qGreen(row[x]); s[3] += qBlue(row[x]); }
            }
            const int n = (x1 - bx) * (y1 - by);
            const QRgb c = qRgba(int(s[1] / n), int(s[2] / n), int(s[3] / n), int(s[0] / n));
            for (int y = by; y < y1; ++y) {
                QRgb *row = reinterpret_cast<QRgb *>(out.scanLine(y));
                for (int x = bx; x < x1; ++x) row[x] = c;
            }
        }
    return out;
}

inline quint32 hash32(quint32 x)
{
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}

QImage gray(const QImage &src)          // luminância em ARGB32 premultiplicado, alfa preservado
{
    return mapRgb(src, [](int &r, int &g, int &b, int, int) { r = g = b = qGray(r, g, b); });
}

QImage emboss(const QImage &src, qreal angleDeg, qreal amount)
{
    const QImage g = straight(gray(src));
    const int w = g.width(), h = g.height();
    const qreal a = qDegreesToRadians(angleDeg);
    const int dx = int(std::lround(std::cos(a))), dy = int(std::lround(std::sin(a)));
    QImage out(src.size(), QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        const QRgb *c = reinterpret_cast<const QRgb *>(g.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const int p1 = qRed(reinterpret_cast<const QRgb *>(g.constScanLine(qBound(0, y + dy, h - 1)))[qBound(0, x + dx, w - 1)]);
            const int p0 = qRed(reinterpret_cast<const QRgb *>(g.constScanLine(qBound(0, y - dy, h - 1)))[qBound(0, x - dx, w - 1)]);
            const int v = clamp8f(float(128 + amount * (p1 - p0)));
            o[x] = qRgba(v, v, v, qAlpha(c[x]));
        }
    }
    return premul(out);
}

QImage edges(const QImage &src, qreal gain)
{
    const QImage g = straight(gray(src));
    const int w = g.width(), h = g.height();
    QImage out(src.size(), QImage::Format_ARGB32);
    auto L = [&](int x, int y) { return qRed(reinterpret_cast<const QRgb *>(g.constScanLine(qBound(0, y, h - 1)))[qBound(0, x, w - 1)]); };
    for (int y = 0; y < h; ++y) {
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        const QRgb *c = reinterpret_cast<const QRgb *>(g.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const int gx = -L(x - 1, y - 1) - 2 * L(x - 1, y) - L(x - 1, y + 1) + L(x + 1, y - 1) + 2 * L(x + 1, y) + L(x + 1, y + 1);
            const int gy = -L(x - 1, y - 1) - 2 * L(x, y - 1) - L(x + 1, y - 1) + L(x - 1, y + 1) + 2 * L(x, y + 1) + L(x + 1, y + 1);
            const int v = clamp8f(float(std::hypot(double(gx), double(gy)) * gain / 4.0));
            o[x] = qRgba(v, v, v, qAlpha(c[x]));
        }
    }
    return premul(out);
}

QImage sketch(const QImage &src, qreal sigma, qreal amount)
{
    const QImage g = gray(src);
    QImage inv = mapRgb(g, [](int &r, int &gg, int &b, int, int) { r = 255 - r; gg = 255 - gg; b = 255 - b; });
    // a inversão não deve mexer na transparência: premultiplicado → reaplica via straight no dodge
    const QImage blur = straight(gaussianBlur(inv, sigma));
    QImage base = straight(g);
    for (int y = 0; y < base.height(); ++y) {
        QRgb *o = reinterpret_cast<QRgb *>(base.scanLine(y));
        const QRgb *b = reinterpret_cast<const QRgb *>(blur.constScanLine(y));
        for (int x = 0; x < base.width(); ++x) {
            const int gv = qRed(o[x]);
            const int bl = qRed(b[x]);
            const int dodge = bl >= 255 ? 255 : qMin(255, gv * 255 / (255 - bl));
            const int v = clamp8f(float(gv + (dodge - gv) * qBound(0.0, amount / 100.0, 1.0)));
            o[x] = qRgba(v, v, v, qAlpha(o[x]));
        }
    }
    return premul(base);
}

// sombra / brilho a partir do canal alfa: pinta "color" com o alfa (deslocado e borrado) por baixo da imagem
QImage shadowUnder(const QImage &src, const QColor &color, qreal dx, qreal dy, qreal blur, qreal gain)
{
    QImage sh(src.size(), QImage::Format_ARGB32_Premultiplied);
    sh.fill(Qt::transparent);
    {
        QImage mask(src.size(), QImage::Format_ARGB32_Premultiplied);
        mask.fill(Qt::transparent);
        QPainter mp(&mask);
        mp.drawImage(QPointF(dx, dy), src);
        mp.end();
        mask = gaussianBlur(mask, blur);
        const QRgb c = color.rgba();
        for (int y = 0; y < sh.height(); ++y) {
            const QRgb *m = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
            QRgb *o = reinterpret_cast<QRgb *>(sh.scanLine(y));
            for (int x = 0; x < sh.width(); ++x) {
                const int a = clamp8f(float(qAlpha(m[x]) * gain * (qAlpha(c) / 255.0)));
                o[x] = qRgba(qRed(c) * a / 255, qGreen(c) * a / 255, qBlue(c) * a / 255, a);
            }
        }
    }
    QPainter p(&sh);
    p.drawImage(0, 0, src);
    return sh;
}

} // namespace

// ================================================== descrição dos filtros

PaintCanvas::FilterInfo PaintCanvas::filterInfo(Filter f)
{
    using P = FilterParam;
    switch (f) {
    case Filter::BrightnessContrast: return {QStringLiteral("Brilho e contraste"), {P{"Brilho", -100, 100, 0, true}, P{"Contraste", -100, 100, 0, true}}, false};
    case Filter::HueSaturation: return {QStringLiteral("Matiz, saturação e luminosidade"), {P{"Matiz", -180, 180, 0, true}, P{"Saturação", -100, 100, 0, true}, P{"Luminosidade", -100, 100, 0, true}}, false};
    case Filter::ColorBalance: return {QStringLiteral("Equilíbrio de cor"), {P{"Vermelho", -100, 100, 0, true}, P{"Verde", -100, 100, 0, true}, P{"Azul", -100, 100, 0, true}}, false};
    case Filter::Levels: return {QStringLiteral("Níveis"), {P{"Preto", 0, 254, 0, true}, P{"Branco", 1, 255, 255, true}, P{"Gama", 0.1, 5.0, 1.0, false}}, false};
    case Filter::Sepia: return {QStringLiteral("Sépia"), {P{"Intensidade", 0, 100, 100, true}}, false};
    case Filter::Posterize: return {QStringLiteral("Posterizar"), {P{"Níveis", 2, 32, 4, true}}, false};
    case Filter::Threshold: return {QStringLiteral("Limiar (preto e branco)"), {P{"Limiar", 0, 255, 128, true}}, false};
    case Filter::GaussianBlur: return {QStringLiteral("Desfoque gaussiano"), {P{"Raio", 0.5, 100, 4, false}}, false};
    case Filter::BoxBlur: return {QStringLiteral("Desfoque de caixa"), {P{"Raio", 1, 100, 3, true}}, false};
    case Filter::MotionBlur: return {QStringLiteral("Desfoque de movimento"), {P{"Distância", 2, 100, 15, true}, P{"Ângulo", 0, 359, 0, true}}, false};
    case Filter::Sharpen: return {QStringLiteral("Nitidez"), {P{"Raio", 0.5, 20, 1.5, false}, P{"Quantidade", 0, 500, 100, true}}, false};
    case Filter::Denoise: return {QStringLiteral("Reduzir ruído (mediana)"), {P{"Raio", 1, 2, 1, true}}, false};
    case Filter::Pixelate: return {QStringLiteral("Pixelizar"), {P{"Tamanho do bloco", 2, 200, 8, true}}, false};
    case Filter::Noise: return {QStringLiteral("Ruído / granulado"), {P{"Quantidade", 0, 100, 25, true}, P{"Monocromático (0/1)", 0, 1, 1, true}}, false};
    case Filter::Vignette: return {QStringLiteral("Vinheta"), {P{"Intensidade", 0, 100, 60, true}, P{"Tamanho da área clara", 0, 100, 40, true}}, true};
    case Filter::Emboss: return {QStringLiteral("Relevo"), {P{"Ângulo", 0, 359, 135, true}, P{"Intensidade", 0.1, 5, 1, false}}, false};
    case Filter::EdgeDetect: return {QStringLiteral("Detectar bordas"), {P{"Ganho", 0.1, 8, 1.5, false}}, false};
    case Filter::Sketch: return {QStringLiteral("Esboço a lápis"), {P{"Raio", 1, 50, 2, false}, P{"Intensidade", 0, 100, 100, true}}, false};
    case Filter::DropShadow: return {QStringLiteral("Sombra projetada (usa a transparência)"), {P{"Distância", 0, 200, 8, true}, P{"Ângulo", 0, 359, 45, true}, P{"Desfoque", 0, 60, 6, false}, P{"Opacidade", 0, 100, 60, true}}, true};
    case Filter::Glow: return {QStringLiteral("Brilho externo (usa a transparência)"), {P{"Raio", 1, 60, 10, false}, P{"Intensidade", 0, 300, 150, true}}, true};
    }
    return {};
}

PaintCanvas::FilterParams PaintCanvas::defaultFilterParams(Filter f)
{
    FilterParams p;
    for (const FilterParam &d : filterInfo(f).params) p.values << d.def;
    p.color = (f == Filter::Glow) ? QColor(255, 220, 80) : QColor(0, 0, 0);
    return p;
}

// ================================================== o filtro em si

QImage PaintCanvas::applyFilterToImage(Filter f, const QImage &input, const FilterParams &params)
{
    const QImage src = input.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    FilterParams p = params;
    const auto info = filterInfo(f);
    while (p.values.size() < info.params.size()) p.values << info.params[p.values.size()].def;   // faltantes = padrão
    const auto v = [&](int i) { return p.values[i]; };

    switch (f) {
    case Filter::BrightnessContrast: {
        const double br = v(0) * 2.55, c = v(1) * 2.55;
        const double k = (259.0 * (c + 255.0)) / (255.0 * (259.0 - c));
        int lut[256];
        for (int i = 0; i < 256; ++i) lut[i] = clamp8f(float(k * (i + br - 128.0) + 128.0));
        return mapRgb(src, [&](int &r, int &g, int &b, int, int) { r = lut[r]; g = lut[g]; b = lut[b]; });
    }
    case Filter::HueSaturation: {
        const double hs = v(0) / 360.0, sat = v(1) / 100.0, lum = v(2) / 100.0;
        QImage out = straight(src);
        for (int y = 0; y < out.height(); ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(out.scanLine(y));
            for (int x = 0; x < out.width(); ++x) {
                QColor c = QColor::fromRgb(row[x]);
                float h, s, l, a;
                c.getHslF(&h, &s, &l, &a);
                if (h >= 0) { h += hs; h -= std::floor(h); } else h = 0;
                s = sat >= 0 ? s + (1 - s) * sat : s * (1 + sat);
                l = lum >= 0 ? l + (1 - l) * lum : l * (1 + lum);
                c.setHslF(h, qBound(0.0, s, 1.0), qBound(0.0, l, 1.0), a);
                row[x] = c.rgba();
            }
        }
        return premul(out);
    }
    case Filter::ColorBalance: {
        const int dr = int(v(0) * 2.55), dg = int(v(1) * 2.55), db = int(v(2) * 2.55);
        return mapRgb(src, [&](int &r, int &g, int &b, int, int) { r += dr; g += dg; b += db; });
    }
    case Filter::Levels: {
        const double bl = v(0), wh = qMax(bl + 1, v(1)), gm = 1.0 / qMax(0.1, v(2));
        int lut[256];
        for (int i = 0; i < 256; ++i) lut[i] = clamp8f(float(std::pow(qBound(0.0, (i - bl) / (wh - bl), 1.0), gm) * 255.0));
        return mapRgb(src, [&](int &r, int &g, int &b, int, int) { r = lut[r]; g = lut[g]; b = lut[b]; });
    }
    case Filter::Sepia: {
        const double k = v(0) / 100.0;
        return mapRgb(src, [&](int &r, int &g, int &b, int, int) {
            const int sr = int(0.393 * r + 0.769 * g + 0.189 * b), sg = int(0.349 * r + 0.686 * g + 0.168 * b), sb = int(0.272 * r + 0.534 * g + 0.131 * b);
            r = int(r + (qMin(255, sr) - r) * k); g = int(g + (qMin(255, sg) - g) * k); b = int(b + (qMin(255, sb) - b) * k);
        });
    }
    case Filter::Posterize: {
        const int n = qMax(2, int(v(0)));
        int lut[256];
        for (int i = 0; i < 256; ++i) lut[i] = int(std::lround(std::round(i * (n - 1) / 255.0) * 255.0 / (n - 1)));
        return mapRgb(src, [&](int &r, int &g, int &b, int, int) { r = lut[r]; g = lut[g]; b = lut[b]; });
    }
    case Filter::Threshold: {
        const int t = int(v(0));
        return mapRgb(src, [&](int &r, int &g, int &b, int, int) { r = g = b = qGray(r, g, b) >= t ? 255 : 0; });
    }
    case Filter::GaussianBlur: return gaussianBlur(src, v(0));
    case Filter::BoxBlur: return boxBlur(src, int(v(0)), 1);
    case Filter::MotionBlur: return motionBlur(src, int(v(0)), v(1));
    case Filter::Sharpen: return sharpen(src, v(0), v(1) / 100.0);
    case Filter::Denoise: return median(src, int(v(0)));
    case Filter::Pixelate: return pixelate(src, int(v(0)));
    case Filter::Noise: {
        const double amt = v(0) * 2.55;
        const bool mono = v(1) >= 0.5;
        const int w = src.width();
        return mapRgb(src, [&](int &r, int &g, int &b, int x, int y) {
            const quint32 h = hash32(quint32(y) * quint32(w) + quint32(x) + 12345u);
            auto n = [&](quint32 k) { return (int((k & 0xffff)) / 65535.0 - 0.5) * 2.0 * amt; };
            if (mono) { const int d = int(n(h)); r += d; g += d; b += d; }
            else { r += int(n(h)); g += int(n(h >> 7 ^ h * 2654435761u)); b += int(n(hash32(h))); }
        });
    }
    case Filter::Vignette: {
        const int w = src.width(), h = src.height();
        const double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0, k = v(0) / 100.0, r0 = v(1) / 100.0;
        const double maxd = std::hypot(cx, cy);
        const QColor col = p.color;
        return mapRgb(src, [&](int &r, int &g, int &b, int x, int y) {
            const double d = maxd > 0 ? std::hypot(x - cx, y - cy) / maxd : 0;
            double t = qBound(0.0, (d - r0) / qMax(0.001, 1.0 - r0), 1.0);
            t = t * t * k;
            r = int(r + (col.red() - r) * t); g = int(g + (col.green() - g) * t); b = int(b + (col.blue() - b) * t);
        });
    }
    case Filter::Emboss: return emboss(src, v(0), v(1));
    case Filter::EdgeDetect: return edges(src, v(0));
    case Filter::Sketch: return sketch(src, v(0), v(1));
    case Filter::DropShadow: {
        const qreal a = qDegreesToRadians(v(1));
        QColor c = p.color;
        c.setAlphaF(qBound(0.0, v(3) / 100.0, 1.0));
        return shadowUnder(src, c, std::cos(a) * v(0), std::sin(a) * v(0), v(2), 1.0);
    }
    case Filter::Glow: return shadowUnder(src, p.color, 0, 0, v(0), v(1) / 100.0);
    }
    return src;
}

// ================================================== uso no widget

void PaintCanvas::applyFilter(Filter f, const FilterParams &params)
{
    if (m_mouseDown) return;
    cancelFilterPreview();
    beginFilterPreview(f, params);
    commitFilterPreview();
}

void PaintCanvas::beginFilterPreview(Filter f, const FilterParams &params)
{
    if (m_mouseDown) return;
    cancelFilterPreview();
    finishPending();
    commitSelection();
    const QRect r = m_hasSel ? m_selRect.intersected(m_image.rect()) : m_image.rect();
    if (r.isEmpty()) return;
    m_fp.active = true;
    m_fp.filter = f;
    m_fp.params = params;
    m_fp.rect = r;
    m_fp.src = m_image.copy(r);
    if (!m_fpInit) {
        m_fpInit = true;
        m_fpTimer.setSingleShot(true);
        m_fpTimer.setInterval(30);
        connect(&m_fpTimer, &QTimer::timeout, this, [this] { recomputeFilterPreview(); });
    }
    recomputeFilterPreview();
    emit filterPreviewChanged(true);
}

void PaintCanvas::recomputeFilterPreview()
{
    if (!m_fp.active) return;
    m_fpTimer.stop();
    m_fp.result = applyFilterToImage(m_fp.filter, m_fp.src, m_fp.params);
    m_fp.shown = m_fp.result;
    update();
}

void PaintCanvas::updateFilterPreview(const FilterParams &params)
{
    if (!m_fp.active) return;
    m_fp.params = params;
    m_fpTimer.start();           // junta várias mudanças seguidas de controle
}

void PaintCanvas::commitFilterPreview()
{
    if (!m_fp.active) return;
    recomputeFilterPreview();
    const QImage snapshot = m_image;
    {
        QPainter p(&m_image);
        if (m_hasSel && !m_selPath.isEmpty()) p.setClipPath(m_selPath);      // seleção livre: só dentro do contorno
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(m_fp.rect.topLeft(), m_fp.result);
    }
    pushUndo(snapshot);
    m_fp = FilterPreview();
    emit filterPreviewChanged(false);
    update();
}

void PaintCanvas::cancelFilterPreview()
{
    if (!m_fp.active) return;
    m_fpTimer.stop();
    m_fp = FilterPreview();
    emit filterPreviewChanged(false);
    update();
}

void PaintCanvas::paintFilterPreview(QPainter &p) const
{
    if (!m_fp.active || m_fp.shown.isNull()) return;
    p.save();
    if (m_hasSel && !m_selPath.isEmpty()) {
        QTransform t;
        t.translate(m_offset.x(), m_offset.y());
        t.scale(m_zoom, m_zoom);
        p.setClipPath(t.map(m_selPath), Qt::IntersectClip);
    }
    const QRectF dst(toWidget(m_fp.rect.topLeft()), QSizeF(m_fp.rect.size()) * m_zoom);
    const QRect imgRect = QRectF(m_offset, QSizeF(m_image.size()) * m_zoom).toAlignedRect();
    const QRect d = dst.toAlignedRect();
    // o resultado pode ter transparência diferente da original: refaz o xadrez por baixo
    p.drawTiledPixmap(d, m_checker, QPointF((d.left() - imgRect.left()) % 16, (d.top() - imgRect.top()) % 16));
    p.setRenderHint(QPainter::SmoothPixmapTransform, m_zoom < 1.0);
    p.drawImage(dst, m_fp.shown);
    p.restore();
}
