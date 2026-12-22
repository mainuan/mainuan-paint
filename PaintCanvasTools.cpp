#include "PaintCanvas.h"

#include <QInputDialog>
#include <QRandomGenerator>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

inline QPoint floorPoint(const QPointF &p) { return QPoint(qFloor(p.x()), qFloor(p.y())); }
inline QPointF pixelCenter(const QPointF &p) { return QPointF(std::floor(p.x()) + 0.5, std::floor(p.y()) + 0.5); }
inline int div255(int v) { return (v + 127) / 255; }

QRect segmentRect(const QPointF &a, const QPointF &b, qreal w)
{
    const qreal m = w * 1.0 + 4.0;
    return QRectF(QPointF(qMin(a.x(), b.x()) - m, qMin(a.y(), b.y()) - m),
                  QPointF(qMax(a.x(), b.x()) + m, qMax(a.y(), b.y()) + m)).toAlignedRect();
}

} // namespace

// ------------------------------------------------------- pipeline de traço

void PaintCanvas::beginStroke()
{
    ensureLayer();
    m_base = m_image;                 // compartilhado: vira o instantâneo de "desfazer"
    m_strokeBounds = QRect();
    m_strokeMode = QPainter::CompositionMode_SourceOver;
    m_strokeOpacity = m_opacity;
    if (m_tool == Tool::Marker) m_strokeOpacity *= 0.5;   // 100% do marca-texto = 50% de opacidade real
    if (m_tool == Tool::Eraser) m_strokeMode = QPainter::CompositionMode_DestinationOut;
    else if (m_tool == Tool::Marker || m_tool == Tool::Watercolor)
        m_strokeMode = QPainter::CompositionMode_Multiply;   // aquarela: camadas se somam como veladuras
    m_stampDist = 0.0;
    m_strokeLen = 0.0;
    m_tipDir = 0.0;
    m_tipDirValid = false;
    if (m_tool == Tool::Oil) {
        if (m_wet.size() != m_image.size()) { m_wet = QImage(m_image.size(), QImage::Format_Grayscale8); m_wet.fill(0); }
        initOil();
    }
    m_stroking = true;
}

void PaintCanvas::endStroke(bool commit)
{
    if (!m_stroking) return;
    m_airTimer.stop();
    if (commit) pushUndo(m_base);
    else m_image = m_base;
    if (commit && !m_strokeBounds.isNull() && !m_wet.isNull()) {
        const QRect r = m_strokeBounds.intersected(m_image.rect());
        for (int y = r.top(); y <= r.bottom(); ++y) {
            uchar *w = m_wet.scanLine(y);
            if (m_tool == Tool::Oil) {                       // tinta a óleo fica úmida
                const QRgb *l = reinterpret_cast<const QRgb *>(m_layer.constScanLine(y));
                for (int x = r.left(); x <= r.right(); ++x) w[x] = uchar(qMax<int>(w[x], qAlpha(l[x])));
            } else {                                          // qualquer outra ferramenta "seca" a região
                std::fill(w + r.left(), w + r.right() + 1, uchar(0));
            }
        }
    }
    if (!m_strokeBounds.isNull()) {
        QPainter p(&m_layer);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(m_strokeBounds, Qt::transparent);
    }
    m_base = QImage();
    m_stroking = false;
    m_strokeBounds = QRect();
    update();
}

// image = base + layer (com modo/opacidade) apenas na região r
void PaintCanvas::compositeRegion(const QRect &region)
{
    const QRect r = region.intersected(m_image.rect());
    if (r.isEmpty()) return;
    {
        QPainter p(&m_image);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(r.topLeft(), m_base, r);
        p.setCompositionMode(m_strokeMode);
        p.setOpacity(m_strokeOpacity);
        p.drawImage(r.topLeft(), m_layer, r);
    }
    m_strokeBounds = m_strokeBounds.united(r);
    update(widgetRectFor(r));
}

QRect PaintCanvas::sprayAt(const QPointF &c, qreal radius)
{
    QPainter p(&m_layer);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    QColor col = m_strokeColor;
    col.setAlpha(qRound(col.alpha() * 0.35));
    p.setBrush(col);
    QRandomGenerator *rng = QRandomGenerator::global();
    const int dots = qMax(6, int(radius * radius * 0.25));
    for (int i = 0; i < dots; ++i) {
        const qreal ang = rng->generateDouble() * 2 * M_PI;
        const qreal r = radius * std::sqrt(rng->generateDouble());
        p.drawEllipse(QPointF(c.x() + std::cos(ang) * r, c.y() + std::sin(ang) * r), 0.8, 0.8);
    }
    return QRectF(c.x() - radius - 2, c.y() - radius - 2, radius * 2 + 4, radius * 2 + 4).toAlignedRect();
}

void PaintCanvas::strokeTo(const QPointF &to, bool first)
{
    const QPointF from = first ? to : m_lastPos;
    const qreal pr = m_pressureEnabled ? qBound(0.05, m_pressure, 1.0) : 1.0;
    const qreal w = qMax(1.0, m_brushSize * pr);
    QRect dirty = segmentRect(from, to, w);
    const bool dot = first || from == to;
    if (usesTip()) updateTipDirection(from, to);
    const qreal tipAng = tipAngleNow();

    switch (m_tool) {
    case Tool::Pencil: {
        const QPointF a = pixelCenter(from), b = pixelCenter(to);
        if (!first && a == b) { m_lastPos = to; return; }
        QPainter p(&m_layer);
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setPen(QPen(m_strokeColor, w, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        if (first) p.drawPoint(b); else p.drawLine(a, b);
        dirty = segmentRect(a, b, w);
        break;
    }
    case Tool::Brush: {
        dirty = segmentRect(from, to, m_brushSize);
        if (m_hardness < 0.99) {                     // macio: perfil radial linear (ver shapedDab)
            shapedAlong(from, to, w, tipAng);
            break;
        }
        if (customTip()) {
            QPainter p(&m_layer);
            p.setRenderHint(QPainter::Antialiasing, m_antialias);
            p.setPen(Qt::NoPen);
            p.setBrush(m_strokeColor);
            drawTipSweep(p, from, to, w, tipAng, dot);
            break;
        }
        QPainter p(&m_layer);
        p.setRenderHint(QPainter::Antialiasing, m_antialias);
        p.setPen(QPen(m_strokeColor, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (dot) p.drawPoint(to); else p.drawLine(from, to);
        break;
    }
    case Tool::Marker: {
        QPainter p(&m_layer);
        p.setRenderHint(QPainter::Antialiasing, m_antialias);
        dirty = segmentRect(from, to, m_brushSize);
        p.setPen(Qt::NoPen);
        p.setBrush(m_strokeColor);
        drawTipSweep(p, from, to, w, tipAng, dot);
        break;
    }
    case Tool::Calligraphy: {
        const qreal ang = M_PI / 4;
        const QPointF d(std::cos(ang) * w / 2, -std::sin(ang) * w / 2);
        QPainter p(&m_layer);
        p.setRenderHint(QPainter::Antialiasing, m_antialias);
        p.setPen(QPen(m_strokeColor, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(m_strokeColor);
        if (dot) {
            p.drawLine(to - d, to + d);
        } else {
            QPolygonF poly;
            poly << from + d << to + d << to - d << from - d;
            p.drawPolygon(poly);
        }
        break;
    }
    case Tool::Airbrush: {
        const qreal radius = qMax(2.0, m_brushSize * 0.75);
        const qreal len = QLineF(from, to).length();
        const qreal step = qMax(2.0, radius * 0.5);
        const int n = dot ? 1 : qMax(1, qCeil(len / step));
        dirty = QRect();
        for (int i = 1; i <= n; ++i)
            dirty = dirty.united(sprayAt(from + (to - from) * (qreal(i) / n), radius));
        break;
    }
    case Tool::Oil:
        dirty = segmentRect(from, to, m_brushSize);
        oilSegment(from, to, pr, dot, tipAng);
        break;
    case Tool::Crayon: case Tool::Graphite: case Tool::Charcoal: case Tool::Watercolor:
        // a pressão altera a "dureza" do traço (quanto papel aparece), não a largura
        dirty = segmentRect(from, to, m_brushSize);
        textureAlong(from, to, qMax(0.5, m_brushSize / 2.0), pr, tipAng);
        break;
    case Tool::Eraser: {
        QPainter p(&m_layer);
        p.setRenderHint(QPainter::Antialiasing, m_antialias);
        if (customTip()) {
            dirty = segmentRect(from, to, m_brushSize);
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::black);
            drawTipSweep(p, from, to, w, tipAng, dot);
            break;
        }
        p.setPen(QPen(Qt::black, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (dot) p.drawPoint(to); else p.drawLine(from, to);
        break;
    }
    default:
        return;
    }
    m_lastPos = to;
    compositeRegion(dirty);
}

// ------------------------------------------------------ balde / conta-gotas / texto

void PaintCanvas::bucketFill(const QPoint &seed, const QColor &color)
{
    if (!m_image.rect().contains(seed)) return;
    const int w = m_image.width(), h = m_image.height();
    const QImage snapshot = m_image;
    m_image.detach();

    auto row = [this](int y) { return reinterpret_cast<QRgb *>(m_image.scanLine(y)); };
    const QRgb target = row(seed.y())[seed.x()];
    const int tol = m_tolerance;
    auto match = [&](QRgb c) {
        return qAbs(qAlpha(c) - qAlpha(target)) <= tol && qAbs(qRed(c) - qRed(target)) <= tol
            && qAbs(qGreen(c) - qGreen(target)) <= tol && qAbs(qBlue(c) - qBlue(target)) <= tol;
    };

    std::vector<uchar> mask(size_t(w) * h, 0);
    if (m_contiguous) {
        std::vector<QPoint> stack;
        stack.push_back(seed);
        while (!stack.empty()) {
            const QPoint p = stack.back();
            stack.pop_back();
            const int y = p.y();
            const QRgb *r = row(y);
            if (mask[size_t(y) * w + p.x()] || !match(r[p.x()])) continue;
            int xl = p.x(), xr = p.x();
            while (xl > 0 && !mask[size_t(y) * w + xl - 1] && match(r[xl - 1])) --xl;
            while (xr < w - 1 && !mask[size_t(y) * w + xr + 1] && match(r[xr + 1])) ++xr;
            for (int i = xl; i <= xr; ++i) mask[size_t(y) * w + i] = 1;
            for (int ny : {y - 1, y + 1}) {
                if (ny < 0 || ny >= h) continue;
                const QRgb *nr = row(ny);
                bool span = false;
                for (int i = xl; i <= xr; ++i) {
                    const bool ok = !mask[size_t(ny) * w + i] && match(nr[i]);
                    if (ok && !span) { stack.push_back(QPoint(i, ny)); span = true; }
                    else if (!ok) span = false;
                }
            }
        }
    } else {
        for (int y = 0; y < h; ++y) {
            const QRgb *r = row(y);
            for (int x = 0; x < w; ++x)
                if (match(r[x])) mask[size_t(y) * w + x] = 1;
        }
    }

    const bool replace = m_opacity >= 0.999;
    const int alpha = replace ? color.alpha() : qRound(color.alpha() * m_opacity);
    const QRgb src = qPremultiply(qRgba(color.red(), color.green(), color.blue(), alpha));
    const int sa = qAlpha(src), inv = 255 - sa;
    bool any = false;
    for (int y = 0; y < h; ++y) {
        QRgb *r = row(y);
        for (int x = 0; x < w; ++x) {
            if (!mask[size_t(y) * w + x]) continue;
            any = true;
            if (replace) { r[x] = src; continue; }
            const QRgb d = r[x];
            r[x] = qRgba(qMin(255, qRed(src) + div255(qRed(d) * inv)),
                         qMin(255, qGreen(src) + div255(qGreen(d) * inv)),
                         qMin(255, qBlue(src) + div255(qBlue(d) * inv)),
                         qMin(255, sa + div255(qAlpha(d) * inv)));
        }
    }
    if (any) {
        pushUndo(snapshot);
        update();
    } else {
        m_image = snapshot;
    }
}

void PaintCanvas::pickColor(const QPointF &ip, bool primary)
{
    const QPoint p = floorPoint(ip);
    if (!m_image.rect().contains(p)) return;
    const QColor c = m_image.pixelColor(p);
    if (primary) setPrimaryColor(c); else setSecondaryColor(c);
}

// ======================================================= pincéis artísticos

namespace {

// Textura de papel fixa à tela (o "dente" do papel não anda com o pincel).
// Valores uniformes em 0..255 (equalizados), logo um limiar t cobre ~t da área.
struct Grain { quint8 fine[256 * 256]; quint8 coarse[256 * 256]; };

void makeGrain(quint8 *dst, int blur, quint32 seed)
{
    constexpr int N = 256;
    QRandomGenerator rng(seed);
    std::vector<float> a(N * N), b(N * N);
    for (float &v : a) v = float(rng.generateDouble());
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                float s = 0;
                for (int k = -blur; k <= blur; ++k) s += a[y * N + ((x + k) & (N - 1))];
                b[y * N + x] = s / (2 * blur + 1);
            }
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                float s = 0;
                for (int k = -blur; k <= blur; ++k) s += b[((y + k) & (N - 1)) * N + x];
                a[y * N + x] = s / (2 * blur + 1);
            }
    }
    std::vector<int> idx(N * N);
    for (int i = 0; i < N * N; ++i) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](int l, int r) { return a[l] < a[r]; });
    for (int r = 0; r < N * N; ++r) dst[idx[r]] = quint8(r * 255 / (N * N - 1));
}

const Grain &grain()
{
    static const Grain g = [] {
        Grain out;
        makeGrain(out.fine, 1, 1234u);
        makeGrain(out.coarse, 3, 98765u);
        return out;
    }();
    return g;
}

inline float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

// Acumula tinta em um pixel premultiplicado até o teto "cap" (não satura o traço).
inline void blendPx(QRgb &px, float cr, float cg, float cb, float k, float cap)
{
    const int pa = qAlpha(px);
    const float ao = pa / 255.f;
    if (ao >= cap) return;
    const float an = ao + (cap - ao) * k;
    float orr = cr, og = cg, ob = cb;
    if (pa > 0) {
        const float inv = 255.f / pa;
        orr = qRed(px) * inv; og = qGreen(px) * inv; ob = qBlue(px) * inv;
    }
    const float w = (an - ao) / an;
    const float r = orr * (1 - w) + cr * w, g = og * (1 - w) + cg * w, b = ob * (1 - w) + cb * w;
    px = qRgba(int(r * an + 0.5f), int(g * an + 0.5f), int(b * an + 0.5f), int(an * 255.f + 0.5f));
}

} // namespace

void PaintCanvas::textureDab(const QPointF &c, qreal radius, qreal pf, qreal angleDeg)
{
    const Grain &G = grain();
    // eixos da ponta (A = semi-largura, B = semi-espessura) e rotação
    const float A = float(radius), B = float(qMax(0.5, radius * m_tipAspect));
    const float th = float(qDegreesToRadians(angleDeg)), co = std::cos(th), si = std::sin(th);
    const bool sq = m_tipShape == TipShape::Square;
    // caixa que cobre a ponta girada + o ruído de borda (giz/carvão passam um pouco de d = 1)
    const qreal ex = (A * std::abs(co) + B * std::abs(si)) * 1.4 + 1, ey = (A * std::abs(si) + B * std::abs(co)) * 1.4 + 1;
    const int x0 = qMax(0, qFloor(c.x() - ex)), x1 = qMin(m_layer.width() - 1, qCeil(c.x() + ex));
    const int y0 = qMax(0, qFloor(c.y() - ey)), y1 = qMin(m_layer.height() - 1, qCeil(c.y() + ey));
    if (x0 > x1 || y0 > y1) return;

    float flow = 0.5f, cap = 0.95f;
    switch (m_tool) {
    case Tool::Crayon:     flow = 0.55f; cap = 0.95f; break;
    case Tool::Graphite:   flow = 0.22f; cap = 0.85f; break;
    case Tool::Charcoal:   flow = 0.32f; cap = 0.92f; break;
    case Tool::Watercolor: flow = 0.16f; cap = 0.85f; break;
    default: break;
    }
    cap *= float(m_strokeColor.alphaF());
    const float cr = m_strokeColor.red(), cg = m_strokeColor.green(), cb = m_strokeColor.blue();
    const float p = float(pf), cx = float(c.x()), cy = float(c.y());

    for (int y = y0; y <= y1; ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(m_layer.scanLine(y));
        for (int x = x0; x <= x1; ++x) {
            const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            const float u = (dx * co + dy * si) / A, v = (-dx * si + dy * co) / B;
            const float d = sq ? std::max(std::abs(u), std::abs(v)) : std::sqrt(u * u + v * v);
            if (d > 1.4f) continue;
            const size_t gi = (size_t(y & 255) << 8) | size_t(x & 255);
            const float g = G.fine[gi] / 255.f, g2 = G.coarse[gi] / 255.f;
            float cov = 0.f;
            switch (m_tool) {
            case Tool::Crayon: {               // cera: borda áspera, papel aparece nos vales
                const float e = d + (g - 0.5f) * 0.30f;
                if (e >= 1.f) continue;
                cov = clamp01((1.f - e) * 6.f) * clamp01((0.25f + 0.5f * p - g) / 0.15f);
                break;
            }
            case Tool::Graphite: {             // grafite: fino, constrói com a pressão
                if (d >= 1.f) continue;
                cov = clamp01((1.f - d) * 3.f) * clamp01((0.55f + 0.42f * p - g) / 0.30f);
                break;
            }
            case Tool::Charcoal: {             // carvão: borda esfarelada, grão grosso
                const float e = d + (g2 - 0.5f) * 0.70f;
                if (e >= 1.f) continue;
                cov = clamp01((1.f - e) * 3.f) * clamp01((0.20f + 0.55f * p - g) / 0.20f);
                break;
            }
            case Tool::Watercolor: {           // aquarela: lavagem suave, pigmento se deposita no grão
                if (d >= 1.f) continue;
                cov = std::pow(1.f - d, 0.4f) * (0.70f + 0.6f * (1.f - g));
                cov = clamp01(cov);
                break;
            }
            default: continue;
            }
            const float k = cov * flow;
            if (k > 0.002f) blendPx(row[x], cr, cg, cb, k, cap);
        }
    }
}

void PaintCanvas::textureAlong(const QPointF &a, const QPointF &b, qreal radius, qreal pf, qreal angleDeg)
{
    const qreal spacing = qMax(1.0, radius * m_tipAspect * 0.35);
    const QPointF delta = b - a;
    const qreal len = std::hypot(delta.x(), delta.y());
    qreal pos = m_stampDist;
    while (pos <= len) {
        textureDab(len > 0.0 ? a + delta * (pos / len) : a, radius, pf, angleDeg);
        pos += spacing;
    }
    m_stampDist = pos - len;
}

void PaintCanvas::initOil()
{
    m_bristles.clear();
    QRandomGenerator *rng = QRandomGenerator::global();
    const qreal A = qMax(1.0, m_brushSize * 0.5), B = qMax(0.5, A * m_tipAspect);
    const int n = qBound(12, int(m_brushSize * 1.6), 120);
    const qreal bw = qMax(1.2, 2.6 * m_brushSize / n);      // cerdas finas: o traço vira feixe de riscos
    auto halton = [](int i, int base) { double f = 1, r = 0; while (i > 0) { f /= base; r += f * (i % base); i /= base; } return r; };
    const qreal ra = qMax(0.0, A - bw * 0.35), rb = qMax(0.0, B - bw * 0.35);
    for (int i = 0; i < n; ++i) {
        Bristle b;
        if (m_tipShape == TipShape::Square) {                              // cerdas espalhadas no retângulo
            b.off = QPointF((2 * halton(i + 1, 2) - 1) * ra, (2 * halton(i + 1, 3) - 1) * rb);
        } else {                                                           // espiral áurea na elipse
            const qreal rf = std::sqrt((i + 0.5) / n);
            const qreal ang = i * 2.39996 + rng->generateDouble() * 0.25;
            b.off = QPointF(std::cos(ang) * rf * ra, std::sin(ang) * rf * rb);
        }
        b.jitter = float((rng->generateDouble() - 0.5) * 0.24);
        b.reach = float(600.0 + rng->generateDouble() * 1500.0);          // px até a cerda "secar"
        b.width = float(bw * (0.8 + 0.5 * rng->generateDouble()));
        m_bristles << b;
    }
    m_mix[0] = m_strokeColor.red();
    m_mix[1] = m_strokeColor.green();
    m_mix[2] = m_strokeColor.blue();
}

void PaintCanvas::oilSegment(const QPointF &from, const QPointF &to, qreal pf, bool dot, qreal angleDeg)
{
    const qreal len = dot ? 0.0 : std::hypot(to.x() - from.x(), to.y() - from.y());

    // O pincel carrega a tinta que já está na tela: borra/mistura cores (usa o estado antes do traço).
    if (!m_base.isNull()) {
        const qreal R = m_brushSize * 0.35;
        const QPointF pts[5] = {to, to + QPointF(R, 0), to + QPointF(-R, 0), to + QPointF(0, R), to + QPointF(0, -R)};
        float sr = 0, sg = 0, sb = 0, sa = 0;
        for (const QPointF &q : pts) {
            const QPoint ip(qFloor(q.x()), qFloor(q.y()));
            if (!m_base.rect().contains(ip)) continue;
            const QColor c = m_base.pixelColor(ip);
            const float wet = m_wet.isNull() ? 0.f : m_wet.constScanLine(ip.y())[ip.x()] / 255.f;
            const float a = float(c.alphaF()) * wet;
            sr += c.red() * a; sg += c.green() * a; sb += c.blue() * a; sa += a;
        }
        if (sa > 0.05f) {
            const float t = float(1.0 - std::pow(1.0 - 0.010, len)) * clamp01(sa / 5.f);
            m_mix[0] += (sr / sa - m_mix[0]) * t;
            m_mix[1] += (sg / sa - m_mix[1]) * t;
            m_mix[2] += (sb / sa - m_mix[2]) * t;
        }
    }

    QPainter p(&m_layer);
    p.setRenderHint(QPainter::Antialiasing, true);
    const float ca = float(m_strokeColor.alphaF());
    const qreal s = qBound(0.25, pf, 1.0);

    // corpo da tinta sob as cerdas (some só quando o pincel fica seco)
    const float baseA = clamp01((1.f - float(m_strokeLen) / 1350.f) * 2.5f) * ca;
    const qreal th = qDegreesToRadians(angleDeg), co = std::cos(th), si = std::sin(th);
    if (baseA > 0.02f) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(int(m_mix[0] * 0.93f), int(m_mix[1] * 0.93f), int(m_mix[2] * 0.93f), int(baseA * 255)));
        drawTipSweep(p, from, to, qMax(1.0, m_brushSize * 0.8 * s), angleDeg, dot);
    }
    for (const Bristle &b : std::as_const(m_bristles)) {
        const float load = qMax(0.f, 1.f - float(m_strokeLen) / b.reach);
        const float alpha = clamp01(0.35f + load * 1.6f) * ca;       // cerdas vazias deixam riscos finos
        auto shade = [&](float v) { return int(clamp01(v * (1.f + b.jitter) / 255.f) * 255.f + 0.5f); };
        const QPointF o = QPointF(b.off.x() * co - b.off.y() * si, b.off.x() * si + b.off.y() * co) * s;
        const qreal w = qMax(1.0, b.width * s);
        const QPointF a = from + o, e = to + o;
        auto line = [&](const QColor &col, qreal width, const QPointF &d) {
            p.setPen(QPen(col, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            if (dot) p.drawPoint(a + d); else p.drawLine(a + d, e + d);
        };
        line(QColor(shade(m_mix[0]), shade(m_mix[1]), shade(m_mix[2]), int(alpha * 255)), w, QPointF());
        // relevo (impasto): fio de luz de um lado e de sombra do outro
        const QPointF d(qMax(0.7, w * 0.5), qMax(0.7, w * 0.5));
        line(QColor(255, 255, 255, int(26 * alpha)), qMax(1.0, w * 0.35), -d);
        line(QColor(0, 0, 0, int(22 * alpha)), qMax(1.0, w * 0.35), d);
    }
    m_strokeLen += len;
}

// ============================================================ ponta do pincel

namespace {

// Envoltória convexa (Andrew, cadeia monótona): varredura de uma ponta convexa entre dois pontos.
QPolygonF convexHull(QVector<QPointF> pts)
{
    std::sort(pts.begin(), pts.end(), [](const QPointF &a, const QPointF &b) {
        return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
    });
    auto cross = [](const QPointF &o, const QPointF &a, const QPointF &b) {
        return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
    };
    QVector<QPointF> h(2 * pts.size());
    int k = 0;
    for (int i = 0; i < pts.size(); ++i) {
        while (k >= 2 && cross(h[k - 2], h[k - 1], pts[i]) <= 0) --k;
        h[k++] = pts[i];
    }
    for (int i = pts.size() - 2, t = k + 1; i >= 0; --i) {
        while (k >= t && cross(h[k - 2], h[k - 1], pts[i]) <= 0) --k;
        h[k++] = pts[i];
    }
    h.resize(qMax(0, k - 1));
    return QPolygonF(h);
}

} // namespace

QPolygonF PaintCanvas::tipPolygon(const QPointF &c, qreal size, qreal angleDeg) const
{
    const qreal a = qMax(0.5, size * 0.5), b = qMax(0.5, a * m_tipAspect);
    const qreal th = qDegreesToRadians(angleDeg), co = std::cos(th), si = std::sin(th);
    QPolygonF poly;
    auto add = [&](qreal u, qreal v) { poly << QPointF(c.x() + u * co - v * si, c.y() + u * si + v * co); };
    if (m_tipShape == TipShape::Square) {
        add(-a, -b); add(a, -b); add(a, b); add(-a, b);
    } else {
        const int n = qBound(16, int(a * 2), 72);
        for (int i = 0; i < n; ++i) {
            const qreal t = 2 * M_PI * i / n;
            add(a * std::cos(t), b * std::sin(t));
        }
    }
    return poly;
}

void PaintCanvas::drawTipSweep(QPainter &p, const QPointF &a, const QPointF &b, qreal size, qreal angleDeg, bool dot) const
{
    const QPolygonF tb = tipPolygon(b, size, angleDeg);
    if (dot) { p.drawPolygon(tb); return; }
    QVector<QPointF> pts = tipPolygon(a, size, angleDeg).toVector();
    pts += tb.toVector();
    p.drawPolygon(convexHull(pts));
}

void PaintCanvas::updateTipDirection(const QPointF &from, const QPointF &to)
{
    if (!m_tipFollow) return;
    const QPointF d = to - from;
    const qreal len = std::hypot(d.x(), d.y());
    if (len < 1.0) return;
    const qreal ang = std::atan2(d.y(), d.x());
    if (!m_tipDirValid) {                        // 1º movimento define a direção direto (sem "giro" no início)
        m_tipDir = ang;
        m_tipDirValid = true;
        return;
    }
    const QPointF v(std::cos(m_tipDir) * 0.5 + std::cos(ang) * 0.5, std::sin(m_tipDir) * 0.5 + std::sin(ang) * 0.5);
    m_tipDir = std::hypot(v.x(), v.y()) > 0.05 ? std::atan2(v.y(), v.x()) : ang;
}

qreal PaintCanvas::tipAngleNow() const
{
    return m_tipFollow ? qRadiansToDegrees(m_tipDir) + 90.0 + m_tipAngle : m_tipAngle;
}

// Pincel macio: perfil radial LINEAR. O miolo opaco tem raio = dureza * raio da ponta e a opacidade cai
// linearmente até 0 na borda (dureza 0% = cone, sem miolo opaco; dureza 100% = totalmente opaco).
// Os carimbos são combinados pelo MÁXIMO (não somados), então o corte transversal do traço é exatamente
// esse perfil, independente do espaçamento ou da velocidade do mouse.
void PaintCanvas::shapedDab(const QPointF &c, qreal size, qreal angleDeg)
{
    const float A = float(qMax(0.5, size * 0.5)), B = float(qMax(0.5, A * m_tipAspect));
    const float th = float(qDegreesToRadians(angleDeg)), co = std::cos(th), si = std::sin(th);
    const bool sq = m_tipShape == TipShape::Square;
    const qreal ex = A * std::abs(co) + B * std::abs(si) + 1, ey = A * std::abs(si) + B * std::abs(co) + 1;
    const int x0 = qMax(0, qFloor(c.x() - ex)), x1 = qMin(m_layer.width() - 1, qCeil(c.x() + ex));
    const int y0 = qMax(0, qFloor(c.y() - ey)), y1 = qMin(m_layer.height() - 1, qCeil(c.y() + ey));
    if (x0 > x1 || y0 > y1) return;
    const float inner = float(m_hardness), ca = float(m_strokeColor.alphaF());
    const int cr = m_strokeColor.red(), cg = m_strokeColor.green(), cb = m_strokeColor.blue();
    const float cx = float(c.x()), cy = float(c.y());
    for (int y = y0; y <= y1; ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(m_layer.scanLine(y));
        for (int x = x0; x <= x1; ++x) {
            const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            const float u = (dx * co + dy * si) / A, v = (-dx * si + dy * co) / B;
            const float d = sq ? std::max(std::abs(u), std::abs(v)) : std::sqrt(u * u + v * v);
            if (d >= 1.f) continue;
            const float cov = d <= inner ? 1.f : 1.f - (d - inner) / (1.f - inner);
            const int ai = int(cov * ca * 255.f + 0.5f);
            if (ai > qAlpha(row[x])) row[x] = qPremultiply(qRgba(cr, cg, cb, ai));
        }
    }
}

void PaintCanvas::shapedAlong(const QPointF &a, const QPointF &b, qreal size, qreal angleDeg)
{
    const qreal spacing = qMax(0.75, qMax(0.5, size * 0.5 * m_tipAspect) * 0.08);   // denso: sem "contas" ao longo do traço
    const QPointF delta = b - a;
    const qreal len = std::hypot(delta.x(), delta.y());
    qreal pos = m_stampDist;
    while (pos <= len) {
        shapedDab(len > 0.0 ? a + delta * (pos / len) : a, size, angleDeg);
        pos += spacing;
    }
    m_stampDist = pos - len;
}
