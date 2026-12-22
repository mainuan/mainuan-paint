#include "PaintCanvas.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QPainterPathStroker>
#include <QTextLayout>
#include <QTextLine>
#include <QTextOption>
#include <QtMath>

#include <algorithm>
#include <cmath>

// Formas editáveis: a forma desenhada fica como um OBJETO VETORIAL pendente (com alças para mover,
// redimensionar e girar, e propriedades que podem ser alteradas ao vivo). Ela só é rasterizada na
// imagem quando confirmada (Enter, clique fora, troca de ferramenta, salvar, outras operações...).

namespace {
using Tool = PaintCanvas::Tool;

inline QPointF pixelCenter(const QPointF &p) { return QPointF(std::floor(p.x()) + 0.5, std::floor(p.y()) + 0.5); }

QPointF constrainAngle(const QPointF &a, const QPointF &b)
{
    const QPointF d = b - a;
    const qreal step = M_PI / 4;
    const qreal ang = std::round(std::atan2(d.y(), d.x()) / step) * step;
    const qreal len = std::hypot(d.x(), d.y());
    return a + QPointF(std::cos(ang) * len, std::sin(ang) * len);
}

// n-gono regular (primeiro vértice para cima) esticado para preencher a caixa [-hw,hw] x [-hh,hh]
QPolygonF fitPolygonToBox(int n, qreal hw, qreal hh)
{
    QVector<QPointF> unit;
    for (int i = 0; i < n; ++i) {
        const qreal ang = -M_PI / 2 + i * 2 * M_PI / n;
        unit << QPointF(std::cos(ang), std::sin(ang));
    }
    qreal minX = unit[0].x(), maxX = minX, minY = unit[0].y(), maxY = minY;
    for (const QPointF &u : std::as_const(unit)) {
        minX = qMin(minX, u.x()); maxX = qMax(maxX, u.x());
        minY = qMin(minY, u.y()); maxY = qMax(maxY, u.y());
    }
    QPolygonF poly;
    for (const QPointF &u : std::as_const(unit))
        poly << QPointF(-hw + (u.x() - minX) / (maxX - minX) * 2 * hw, -hh + (u.y() - minY) / (maxY - minY) * 2 * hh);
    return poly;
}

QPolygonF arrowPolygon(const QPointF &a, const QPointF &b)
{
    QPolygonF poly;
    const QPointF d = b - a;
    const qreal len = std::hypot(d.x(), d.y());
    if (len < 2) return poly;
    const QPointF u = d / len, n(-u.y(), u.x());
    const qreal head = qBound(4.0, len * 0.12, 40.0);
    const qreal shaft = head * 0.4;
    const qreal hl = qMin(len * 0.5, head * 1.8);
    poly << a + n * shaft << b - u * hl + n * shaft << b - u * hl + n * head << b
         << b - u * hl - n * head << b - u * hl - n * shaft << a - n * shaft;
    return poly;
}

// alças do quadro: 0 TL, 1 T, 2 TR, 3 R, 4 BR, 5 B, 6 BL, 7 L
constexpr int kHX[8] = {-1, 0, 1, 1, 1, 0, -1, -1};
constexpr int kHY[8] = {-1, -1, -1, 0, 1, 1, 1, 0};
constexpr qreal kHandleHit = 8.0;      // raio de captura das alças, em pixels da tela
constexpr qreal kRotateOffset = 28.0;  // distância da alça de rotação até a borda superior

} // namespace

// Layout do texto de uma caixa (as mesmas regras desenham o texto e posicionam o cursor)
void PaintCanvas::layoutText(QTextLayout &lay, const ShapeObj &o) const
{
    lay.setText(o.text);
    lay.setFont(o.font);
    QTextOption opt;
    opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    lay.setTextOption(opt);
    lay.beginLayout();
    qreal y = 0;
    for (;;) {
        QTextLine l = lay.createLine();
        if (!l.isValid()) break;
        l.setLineWidth(qMax<qreal>(1.0, 2 * o.hw));
        l.setPosition(QPointF(0, y));
        y += l.height();
    }
    lay.endLayout();
}

bool PaintCanvas::isFrameShape(Tool t)
{
    switch (t) {
    case Tool::Text: case Tool::Rectangle: case Tool::RoundedRect: case Tool::Ellipse: case Tool::Triangle:
    case Tool::RightTriangle: case Tool::Diamond: case Tool::Pentagon: case Tool::RegularPolygon: case Tool::Star:
        return true;
    default:
        return false;
    }
}

bool PaintCanvas::isShapeTool(Tool t)
{
    return isFrameShape(t) || t == Tool::Line || t == Tool::Curve || t == Tool::Arrow || t == Tool::Polygon;
}

// ------------------------------------------------------------ geometria

QRectF PaintCanvas::shapeRect(const QPointF &a, const QPointF &b) const
{
    QPointF d = b - a;
    if (m_mods & Qt::ShiftModifier) {
        const qreal s = qMax(qAbs(d.x()), qAbs(d.y()));
        d = QPointF(d.x() < 0 ? -s : s, d.y() < 0 ? -s : s);
    }
    QPointF p0 = a, p1 = a + d;
    if (m_mods & Qt::ControlModifier) { p0 = a - d; p1 = a + d; }   // a partir do centro
    return QRectF(p0, p1).normalized();
}

QTransform PaintCanvas::frameXform(const ShapeObj &o) const
{
    QTransform t;
    t.translate(o.center.x(), o.center.y());
    t.rotate(o.rot);
    return t;
}

QPainterPath PaintCanvas::shapePath(const ShapeObj &o, bool *closed) const
{
    QPainterPath path;
    *closed = true;
    switch (o.kind) {
    case Tool::Line:
        *closed = false;
        if (o.pts.size() >= 2) { path.moveTo(o.pts[0]); path.lineTo(o.pts[1]); }
        return path;
    case Tool::Curve:
        *closed = false;
        if (o.pts.size() >= 4) { path.moveTo(o.pts[0]); path.cubicTo(o.pts[1], o.pts[2], o.pts[3]); }
        return path;
    case Tool::Arrow: {
        if (o.pts.size() >= 2) {
            const QPolygonF poly = arrowPolygon(o.pts[0], o.pts[1]);
            if (!poly.isEmpty()) { path.addPolygon(poly); path.closeSubpath(); }
        }
        return path;
    }
    case Tool::Polygon: {
        QPolygonF poly(o.pts);
        if (o.polyOpen && o.hasHover && (poly.isEmpty() || poly.last() != o.hover)) poly << o.hover;
        if (poly.size() < 2) return path;
        if (poly.size() == 2) { *closed = false; path.addPolygon(poly); return path; }
        path.addPolygon(poly);
        path.closeSubpath();
        return path;
    }
    default:
        break;
    }

    // formas com quadro: construídas no sistema local (centro na origem) e depois giradas/movidas
    const qreal hw = o.hw, hh = o.hh;
    QPainterPath local;
    QPolygonF poly;
    switch (o.kind) {
    case Tool::Text:
    case Tool::Rectangle: local.addRect(QRectF(-hw, -hh, 2 * hw, 2 * hh)); break;
    case Tool::RoundedRect: {
        const qreal rad = qMin<qreal>(o.corner, qMin(hw, hh));
        local.addRoundedRect(QRectF(-hw, -hh, 2 * hw, 2 * hh), rad, rad);
        break;
    }
    case Tool::Ellipse: local.addEllipse(QRectF(-hw, -hh, 2 * hw, 2 * hh)); break;
    case Tool::Triangle: poly << QPointF(0, -hh) << QPointF(hw, hh) << QPointF(-hw, hh); break;
    case Tool::RightTriangle: poly << QPointF(-hw, -hh) << QPointF(-hw, hh) << QPointF(hw, hh); break;
    case Tool::Diamond: poly << QPointF(0, -hh) << QPointF(hw, 0) << QPointF(0, hh) << QPointF(-hw, 0); break;
    case Tool::Pentagon: if (hw > 0 && hh > 0) poly = fitPolygonToBox(5, hw, hh); break;
    case Tool::RegularPolygon:
    case Tool::Star: {
        const bool star = (o.kind == Tool::Star);
        const int count = star ? o.starPts * 2 : o.sides;
        for (int i = 0; i < count; ++i) {
            const qreal ang = -M_PI / 2 + i * 2 * M_PI / count;          // 0° = vértice para cima
            const qreal k = (star && (i & 1)) ? o.inner : 1.0;
            poly << QPointF(std::cos(ang) * hw * k, std::sin(ang) * hh * k);
        }
        break;
    }
    default: break;
    }
    if (!poly.isEmpty()) { local.addPolygon(poly); local.closeSubpath(); }
    return frameXform(o).map(local);
}

void PaintCanvas::paintShapeObj(QPainter &p, const ShapeObj &o) const
{
    bool closed = false;
    const QPainterPath path = shapePath(o, &closed);
    if (path.isEmpty()) return;
    p.setRenderHint(QPainter::Antialiasing, o.aa);
    if (o.kind == Tool::Text) {
        p.setRenderHint(QPainter::TextAntialiasing, o.aa);
        if (o.textOpaque) { p.setPen(Qt::NoPen); p.setBrush(o.fill); p.drawPath(path); }
        p.save();
        p.setClipPath(path, Qt::IntersectClip);
        p.translate(o.center);
        p.rotate(o.rot);
        p.setPen(o.outline);
        QTextLayout lay;
        layoutText(lay, o);
        lay.draw(&p, QPointF(-o.hw, -o.hh));
        p.restore();
        return;
    }
    QPen pen(Qt::NoPen);
    QBrush brush(Qt::NoBrush);
    if (!closed || o.fillMode != ShapeFill::FillOnly) {
        pen = QPen(o.outline, o.width, o.style, o.style == Qt::SolidLine ? Qt::RoundCap : Qt::FlatCap,
                   o.kind == Tool::Rectangle ? Qt::MiterJoin : Qt::RoundJoin);
    }
    if (closed) {
        if (o.fillMode == ShapeFill::OutlineAndFill) brush = QBrush(o.fill);
        else if (o.fillMode == ShapeFill::FillOnly) brush = QBrush(o.outline);
    }
    p.setPen(pen);
    p.setBrush(brush);
    p.drawPath(path);
}

// Desenha a forma numa camada transparente e compõe com a opacidade do objeto (contorno e preenchimento
// não se somam na sobreposição). Retorna a região alterada.
QRect PaintCanvas::rasterizeShapeObj(QImage &target, const ShapeObj &o) const
{
    bool closed = false;
    const QPainterPath path = shapePath(o, &closed);
    if (path.isEmpty()) return QRect();
    const int m = int(o.width * 2) + 4;
    const QRect r = path.controlPointRect().adjusted(-m, -m, m, m).toAlignedRect().intersected(target.rect());
    if (r.isEmpty()) return QRect();
    QImage tmp(r.size(), QImage::Format_ARGB32_Premultiplied);
    tmp.fill(Qt::transparent);
    {
        QPainter p(&tmp);
        p.translate(-r.topLeft());
        paintShapeObj(p, o);
    }
    QPainter p(&target);
    p.setOpacity(o.opacity);
    p.drawImage(r.topLeft(), tmp);
    return r;
}

// -------------------------------------------------------------- alças

QPointF PaintCanvas::frameHandleWidget(const ShapeObj &o, int idx) const
{
    return toWidget(frameXform(o).map(QPointF(kHX[idx] * o.hw, kHY[idx] * o.hh)));
}

QPointF PaintCanvas::rotateHandleWidget(const ShapeObj &o) const
{
    const qreal r = qDegreesToRadians(o.rot);
    const QPointF up(std::sin(r), -std::cos(r));      // "para cima" do quadro, em coordenadas da tela
    return frameHandleWidget(o, 1) + up * kRotateOffset;
}

PaintCanvas::ShapeHit PaintCanvas::shapeHitTest(const QPointF &wp) const
{
    ShapeHit h;
    if (!m_obj.active || !m_obj.editing) return h;
    auto near = [&](const QPointF &c) { return std::hypot(wp.x() - c.x(), wp.y() - c.y()) <= kHandleHit; };

    if (isFrameShape(m_obj.kind)) {
        if (near(rotateHandleWidget(m_obj))) { h.kind = ShapeHitKind::Rotate; return h; }
        for (int i = 0; i < 8; ++i)
            if (near(frameHandleWidget(m_obj, i))) { h.kind = ShapeHitKind::Resize; h.index = i; return h; }
        const QPointF lp = frameXform(m_obj).inverted().map(toImage(wp));
        const qreal tol = 4.0 / m_zoom;
        if (qAbs(lp.x()) <= m_obj.hw + tol && qAbs(lp.y()) <= m_obj.hh + tol) h.kind = ShapeHitKind::Body;
        return h;
    }
    for (int i = 0; i < m_obj.pts.size(); ++i)
        if (near(toWidget(m_obj.pts[i]))) { h.kind = ShapeHitKind::Point; h.index = i; return h; }
    bool closed = false;
    const QPainterPath path = shapePath(m_obj, &closed);
    QPainterPathStroker st;
    st.setWidth(m_obj.width + 12.0 / m_zoom);
    const QPointF ip = toImage(wp);
    if (st.createStroke(path).contains(ip) || (closed && path.contains(ip))) h.kind = ShapeHitKind::Body;
    return h;
}

void PaintCanvas::paintShapeOverlay(QPainter &p, const QRect &evRect) const
{
    if (!m_obj.active) return;

    // 1) a própria forma, em vetor, na resolução da tela
    bool closed = false;
    const QPainterPath path = shapePath(m_obj, &closed);
    if (!path.isEmpty()) {
        const QRectF cr = path.controlPointRect();
        const qreal m = m_obj.width * m_zoom * 2 + 6;
        const QRectF wr = QRectF(toWidget(cr.topLeft()), cr.size() * m_zoom).adjusted(-m, -m, m, m);
        const QRect imgRect = QRectF(m_offset, QSizeF(m_image.size()) * m_zoom).toAlignedRect();
        const QRect r = wr.toAlignedRect().intersected(imgRect).intersected(evRect);
        if (!r.isEmpty()) {
            const qreal dpr = devicePixelRatioF();
            QImage tmp(QSize(qCeil(r.width() * dpr), qCeil(r.height() * dpr)), QImage::Format_ARGB32_Premultiplied);
            tmp.setDevicePixelRatio(dpr);
            tmp.fill(Qt::transparent);
            {
                QPainter q(&tmp);
                q.translate(-r.topLeft());
                q.translate(m_offset);
                q.scale(m_zoom, m_zoom);
                paintShapeObj(q, m_obj);
            }
            p.setOpacity(m_obj.opacity);
            p.drawImage(r.topLeft(), tmp);
            p.setOpacity(1.0);
        }
    }

    // 2) alças
    p.setRenderHint(QPainter::Antialiasing, true);
    auto handle = [&](const QPointF &c, bool round) {
        const QRectF r(c.x() - 4, c.y() - 4, 8, 8);
        p.setPen(QPen(QColor(30, 30, 30), 1));
        p.setBrush(Qt::white);
        if (round) p.drawEllipse(r); else p.drawRect(r);
    };
    auto dashed = [&](const QLineF &l) {
        p.setPen(QPen(Qt::white, 1)); p.drawLine(l);
        QPen d(QColor(30, 30, 30), 1, Qt::CustomDashLine); d.setDashPattern({4, 4});
        p.setPen(d); p.drawLine(l);
    };

    if (m_obj.editing && isFrameShape(m_obj.kind)) {
        // contorno do quadro: TL, TR, BR, BL
        const QPointF tl = frameHandleWidget(m_obj, 0), tr = frameHandleWidget(m_obj, 2);
        const QPointF br = frameHandleWidget(m_obj, 4), bl = frameHandleWidget(m_obj, 6);
        dashed(QLineF(tl, tr)); dashed(QLineF(tr, br)); dashed(QLineF(br, bl)); dashed(QLineF(bl, tl));
        const QPointF top = frameHandleWidget(m_obj, 1), rot = rotateHandleWidget(m_obj);
        p.setPen(QPen(QColor(30, 30, 30), 1));
        p.drawLine(top, rot);
        for (int i = 0; i < 8; ++i) handle(frameHandleWidget(m_obj, i), false);
        p.setPen(QPen(QColor(30, 30, 30), 1));
        p.setBrush(QColor(120, 200, 255));
        p.drawEllipse(rot, 5, 5);
        if (m_obj.kind == Tool::Text) {                                     // cursor de texto
            QTextLayout lay;
            layoutText(lay, m_obj);
            const int cpos = qBound(0, m_obj.caret, m_obj.text.size());
            QTextLine l = lay.lineForTextPosition(cpos);
            if (l.isValid()) {
                const qreal x = l.cursorToX(cpos);
                const QTransform ft = frameXform(m_obj);
                const QPointF a = toWidget(ft.map(QPointF(x - m_obj.hw, l.y() - m_obj.hh)));
                const QPointF b = toWidget(ft.map(QPointF(x - m_obj.hw, l.y() + l.height() - m_obj.hh)));
                p.setPen(QPen(Qt::white, 3)); p.drawLine(a, b);
                p.setPen(QPen(Qt::black, 1)); p.drawLine(a, b);
            }
        }
    } else if (m_obj.editing) {
        if (m_obj.kind == Tool::Curve && m_obj.pts.size() >= 4) {          // hastes das alças de controle
            dashed(QLineF(toWidget(m_obj.pts[0]), toWidget(m_obj.pts[1])));
            dashed(QLineF(toWidget(m_obj.pts[3]), toWidget(m_obj.pts[2])));
        }
        for (const QPointF &pt : m_obj.pts) handle(toWidget(pt), true);
    } else if (m_obj.kind == Tool::Polygon && m_obj.polyOpen) {
        for (int i = 0; i < m_obj.pts.size(); ++i) {                       // o 1º vértice indica onde fechar
            const QPointF w = toWidget(m_obj.pts[i]);
            p.setPen(QPen(QColor(30, 30, 30), 1));
            p.setBrush(i == 0 ? QColor(120, 200, 255) : QColor(255, 255, 255));
            p.drawEllipse(w, i == 0 ? 5.0 : 3.0, i == 0 ? 5.0 : 3.0);
        }
    }
}

// --------------------------------------------------------- ciclo de vida

void PaintCanvas::startShape(const QPointF &sp, Qt::MouseButton button)
{
    commitSelection();
    ShapeObj o;
    o.active = true;
    o.kind = m_tool;
    o.swapped = (button == Qt::RightButton);
    o.outline = o.swapped ? m_secondary : m_primary;
    o.fill = o.swapped ? m_primary : m_secondary;
    o.width = m_brushSize;
    o.style = m_lineStyle;
    o.fillMode = m_shapeFill;
    o.corner = m_cornerRadius;
    o.sides = m_polySides;
    o.starPts = m_starPoints;
    o.inner = m_starInner;
    o.opacity = m_opacity;
    o.aa = m_antialias;
    o.font = m_font;
    o.textOpaque = m_textOpaque;
    o.anchor = sp;
    if (isFrameShape(o.kind)) {
        o.center = sp;
        o.rot = (o.kind == Tool::Text) ? 0.0 : m_shapeRot;
    } else if (o.kind == Tool::Line || o.kind == Tool::Arrow) {
        o.pts = {sp, sp};
    } else if (o.kind == Tool::Curve) {
        o.pts = {sp, sp, sp, sp};
        o.curveStage = 1;
    } else if (o.kind == Tool::Polygon) {
        o.pts = {sp};
        o.polyOpen = true;
        o.hover = sp;
        o.hasHover = true;
    }
    m_obj = o;
    m_shapeOp = ShapeOp::Creating;
    emit historyChanged();
    update();
}

void PaintCanvas::updateCreation(const QPointF &sp)
{
    ShapeObj &o = m_obj;
    if (isFrameShape(o.kind)) {
        if (o.kind == Tool::RegularPolygon || o.kind == Tool::Star) {      // arrasta-se a partir do CENTRO
            const QPointF d = sp - o.anchor;
            o.center = o.anchor;
            o.hw = o.hh = std::hypot(d.x(), d.y());
        } else {
            const QRectF r = shapeRect(o.anchor, sp);
            o.center = r.center();
            o.hw = r.width() / 2;
            o.hh = r.height() / 2;
        }
    } else if (o.kind == Tool::Line || o.kind == Tool::Arrow) {
        o.pts[1] = (m_mods & Qt::ShiftModifier) ? pixelCenter(constrainAngle(o.anchor, sp)) : sp;
    } else if (o.kind == Tool::Polygon) {
        o.hover = sp;
        o.hasHover = true;
    } else if (o.kind == Tool::Curve) {
        switch (o.curveStage) {
        case 1:
            o.pts[3] = sp;
            o.pts[1] = o.pts[0] + (sp - o.pts[0]) / 3.0;
            o.pts[2] = o.pts[0] + (sp - o.pts[0]) * (2.0 / 3.0);
            break;
        case 3: o.pts[1] = o.pts[2] = sp; break;
        case 5: o.pts[2] = sp; break;
        default: break;
        }
    }
    update();
}

void PaintCanvas::finishCreation()
{
    ShapeObj &o = m_obj;
    if (isFrameShape(o.kind)) {
        o.hw = qMax(0.5, o.hw);
        o.hh = qMax(0.5, o.hh);
    }
    o.editing = true;
    o.polyOpen = false;
    o.hasHover = false;
    o.curveStage = 0;
    m_shapeOp = ShapeOp::None;
    emit shapeEditingChanged(true);
    if (isFrameShape(o.kind)) emit shapeRotationChanged(int(std::lround(o.rot)) % 360);
    emit historyChanged();
    update();
}

void PaintCanvas::closePolygon()
{
    if (!m_obj.active || m_obj.kind != Tool::Polygon || !m_obj.polyOpen) return;
    while (m_obj.pts.size() > 1 && QLineF(m_obj.pts.last(), m_obj.pts[m_obj.pts.size() - 2]).length() < 0.5)
        m_obj.pts.removeLast();                              // o 2º clique do duplo-clique duplicou o vértice
    if (m_obj.pts.size() < 3) { cancelShape(); return; }
    finishCreation();
}

void PaintCanvas::commitShape()
{
    if (!m_obj.active) return;
    if (!m_obj.editing) {
        if (m_obj.kind == Tool::Polygon && m_obj.polyOpen && m_obj.pts.size() >= 3) closePolygon();
        if (!m_obj.active || !m_obj.editing) { cancelShape(); return; }
    }
    if (m_obj.kind == Tool::Text && m_obj.text.isEmpty()) { cancelShape(); return; }
    const QImage snapshot = m_image;
    const QRect r = rasterizeShapeObj(m_image, m_obj);
    m_obj = ShapeObj();
    m_shapeOp = ShapeOp::None;
    m_mouseDown = false;
    if (!r.isEmpty()) {
        pushUndo(snapshot);
        if (!m_wet.isNull()) {                               // a região deixa de estar "molhada" para o pincel a óleo
            for (int y = r.top(); y <= r.bottom(); ++y)
                std::fill(m_wet.scanLine(y) + r.left(), m_wet.scanLine(y) + r.right() + 1, uchar(0));
        }
    }
    emit shapeEditingChanged(false);
    emit historyChanged();
    update();
}

void PaintCanvas::cancelShape()
{
    if (!m_obj.active) return;
    m_obj = ShapeObj();
    m_shapeOp = ShapeOp::None;
    m_mouseDown = false;
    emit shapeEditingChanged(false);
    emit historyChanged();
    update();
}

void PaintCanvas::cancelPending() { cancelShape(); }
void PaintCanvas::finishPending() { commitShape(); }

// ------------------------------------------------------------- interação

void PaintCanvas::shapePress(const QPointF &wp, const QPointF &ip)
{
    const QPointF sp = pixelCenter(ip);

    // 1) formas que se criam com vários cliques (polígono livre, curva em estágios)
    if (m_obj.active && !m_obj.editing) {
        if (m_obj.kind == Tool::Polygon && m_obj.polyOpen) {
            const QPointF first = toWidget(m_obj.pts.first());
            if (m_obj.pts.size() >= 3 && std::hypot(wp.x() - first.x(), wp.y() - first.y()) < 8) {
                closePolygon();
                m_mouseDown = false;
            } else {
                m_obj.pts << sp;
                m_obj.hover = sp;
                update();
            }
            return;
        }
        if (m_obj.kind == Tool::Curve && (m_obj.curveStage == 2 || m_obj.curveStage == 4)) {
            m_obj.curveStage += 1;                           // 2 -> 3 (1ª curvatura), 4 -> 5 (2ª curvatura)
            m_shapeOp = ShapeOp::Creating;
            updateCreation(sp);
            return;
        }
        cancelShape();
        m_mouseDown = true;
    }

    // 2) forma pronta, em edição: alças / mover / ou clique fora (confirma e começa outra)
    if (m_obj.active && m_obj.editing) {
        const ShapeHit h = shapeHitTest(wp);
        if (h.kind == ShapeHitKind::Body && m_obj.kind == Tool::Text) {
            const QPointF lp = frameXform(m_obj).inverted().map(ip);
            const qreal edge = 6.0 / m_zoom;
            if (qAbs(lp.x()) < m_obj.hw - edge && qAbs(lp.y()) < m_obj.hh - edge) {    // interior: posiciona o cursor
                textSetCaretAt(wp);
                m_shapeOp = ShapeOp::None;
                return;
            }
        }
        if (h.kind != ShapeHitKind::None) {
            m_opHit = h;
            m_opStart = m_obj;
            m_opAnchor = ip;
            m_shapeOp = h.kind == ShapeHitKind::Rotate ? ShapeOp::Rotating
                      : h.kind == ShapeHitKind::Resize ? ShapeOp::Resizing
                      : h.kind == ShapeHitKind::Point ? ShapeOp::MovingPoint : ShapeOp::Moving;
            return;
        }
        commitShape();
        m_mouseDown = true;
    }

    // 3) nova forma
    startShape(sp, m_activeButton);
}

void PaintCanvas::shapeDrag(const QPointF &, const QPointF &ip)
{
    if (!m_obj.active) return;
    switch (m_shapeOp) {
    case ShapeOp::Creating:
        updateCreation(pixelCenter(ip));
        break;
    case ShapeOp::Moving: {
        const QPointF d(std::round(ip.x() - m_opAnchor.x()), std::round(ip.y() - m_opAnchor.y()));
        m_obj = m_opStart;
        m_obj.center += d;
        for (QPointF &pt : m_obj.pts) pt += d;
        update();
        break;
    }
    case ShapeOp::MovingPoint: {
        QPointF np = pixelCenter(ip);
        if ((m_mods & Qt::ShiftModifier) && (m_obj.kind == Tool::Line || m_obj.kind == Tool::Arrow))
            np = pixelCenter(constrainAngle(m_opStart.pts[1 - m_opHit.index], np));
        m_obj.pts[m_opHit.index] = np;
        update();
        break;
    }
    case ShapeOp::Rotating: {
        const QPointF d = ip - m_opStart.center;
        qreal ang = qRadiansToDegrees(std::atan2(d.y(), d.x())) + 90.0;
        if (m_mods & Qt::ShiftModifier) ang = std::round(ang / 15.0) * 15.0;
        ang = std::fmod(std::fmod(ang, 360.0) + 360.0, 360.0);
        m_obj.rot = ang;
        m_shapeRot = ang;
        emit shapeRotationChanged(int(std::lround(ang)) % 360);
        update();
        break;
    }
    case ShapeOp::Resizing: {
        const int idx = m_opHit.index, sx = kHX[idx], sy = kHY[idx];
        const ShapeObj &s = m_opStart;
        const QPointF m = qFuzzyIsNull(s.rot) ? pixelCenter(ip) : ip;       // sem rotação, encaixa nos pixels
        const QPointF lm = frameXform(s).inverted().map(m);
        qreal hw = s.hw, hh = s.hh;
        QPointF dc(0, 0);                                                    // deslocamento do centro (local)
        if (sx != 0) { hw = qMax(0.5, (sx * lm.x() + s.hw) / 2); dc.setX(sx * (hw - s.hw)); }
        if (sy != 0) { hh = qMax(0.5, (sy * lm.y() + s.hh) / 2); dc.setY(sy * (hh - s.hh)); }
        if ((m_mods & Qt::ShiftModifier) && sx != 0 && sy != 0 && s.hw > 0 && s.hh > 0) {   // canto + Shift: proporcional
            const qreal k = qMax(hw / s.hw, hh / s.hh);
            hw = s.hw * k; hh = s.hh * k;
            dc = QPointF(sx * (hw - s.hw), sy * (hh - s.hh));
        }
        QTransform r; r.rotate(s.rot);
        m_obj = s;
        m_obj.hw = hw;
        m_obj.hh = hh;
        m_obj.center = s.center + r.map(dc);
        update();
        break;
    }
    case ShapeOp::None:
        break;
    }
}

void PaintCanvas::shapeRelease(const QPointF &wp)
{
    if (!m_obj.active) { m_shapeOp = ShapeOp::None; return; }
    if (m_shapeOp == ShapeOp::Creating) {
        const QPointF sp = pixelCenter(toImage(wp));
        updateCreation(sp);
        if (m_obj.kind == Tool::Curve) {
            switch (m_obj.curveStage) {
            case 1:
                if (m_obj.pts[3] == m_obj.pts[0]) { cancelShape(); return; }
                m_obj.curveStage = 2;
                break;
            case 3: m_obj.curveStage = 4; break;
            case 5: finishCreation(); return;
            default: break;
            }
        } else if (m_obj.kind != Tool::Polygon) {
            const bool degenerate = (sp == m_obj.anchor);
            if (degenerate && m_obj.kind == Tool::Text) {            // clique simples: caixa padrão a partir do ponto
                const qreal h = QFontMetricsF(m_obj.font).height() + 4;
                m_obj.hw = 120; m_obj.hh = h / 2;
                m_obj.center = m_obj.anchor + QPointF(m_obj.hw, m_obj.hh);
            } else if (degenerate) { cancelShape(); return; }
            finishCreation();
            return;
        }
    }
    m_shapeOp = ShapeOp::None;
    update();
}

void PaintCanvas::shapeHover(const QPointF &wp, const QPointF &ip)
{
    if (m_spaceHeld || m_panning) return;
    if (m_obj.active && !m_obj.editing && m_obj.kind == Tool::Polygon && m_obj.polyOpen) {
        m_obj.hover = pixelCenter(ip);
        m_obj.hasHover = true;
        update();
        return;
    }
    Qt::CursorShape cs = Qt::CrossCursor;
    if (m_obj.active && m_obj.editing) {
        const ShapeHit h = shapeHitTest(wp);
        static const Qt::CursorShape resize[8] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor,
                                                  Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor};
        switch (h.kind) {
        case ShapeHitKind::Rotate: cs = Qt::PointingHandCursor; break;
        case ShapeHitKind::Resize: cs = resize[h.index]; break;
        case ShapeHitKind::Point:
        case ShapeHitKind::Body: cs = Qt::SizeAllCursor; break;
        case ShapeHitKind::None: break;
        }
    }
    setCursor(cs);
}

void PaintCanvas::nudgeShape(int dx, int dy)
{
    if (!m_obj.active || !m_obj.editing) return;
    m_obj.center += QPointF(dx, dy);
    for (QPointF &pt : m_obj.pts) pt += QPointF(dx, dy);
    update();
}

// ---------------------------------------- propriedades alteráveis ao vivo

void PaintCanvas::setShapeRotation(qreal deg)
{
    m_shapeRot = deg;
    if (m_obj.active && isFrameShape(m_obj.kind)) { m_obj.rot = deg; update(); }
}

// ------------------------------------------------------------------ texto

void PaintCanvas::setTextFont(const QFont &f)
{
    m_font = f;
    if (m_obj.active && m_obj.kind == Tool::Text) { m_obj.font = f; update(); }
}

void PaintCanvas::setTextOpaque(bool on)
{
    m_textOpaque = on;
    if (m_obj.active && m_obj.kind == Tool::Text) { m_obj.textOpaque = on; update(); }
}

void PaintCanvas::textSetCaretAt(const QPointF &wp)
{
    const QPointF lp = frameXform(m_obj).inverted().map(toImage(wp)) + QPointF(m_obj.hw, m_obj.hh);
    QTextLayout lay;
    layoutText(lay, m_obj);
    int pos = m_obj.text.size();
    for (int i = 0; i < lay.lineCount(); ++i) {
        const QTextLine l = lay.lineAt(i);
        if (lp.y() < l.y() + l.height() || i == lay.lineCount() - 1) { pos = l.xToCursor(lp.x()); break; }
    }
    m_obj.caret = qBound(0, pos, m_obj.text.size());
    update();
}

// Digitação direta na caixa: caracteres, Backspace/Delete, setas, Home/End, Enter (nova linha),
// Ctrl+Enter ou Esc confirmam. Retorna true se a tecla foi consumida.
bool PaintCanvas::textKey(QKeyEvent *e)
{
    if (!textEditing()) return false;
    QString &t = m_obj.text;
    int &c = m_obj.caret;
    c = qBound(0, c, t.size());
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    QTextLayout lay;
    auto lineMove = [&](int dir) {                         // cursor para a linha de cima/baixo mantendo o x
        layoutText(lay, m_obj);
        const int li = lay.lineForTextPosition(c).isValid() ? lay.lineForTextPosition(c).lineNumber() : 0;
        const int ni = li + dir;
        if (ni < 0 || ni >= lay.lineCount()) return;
        const qreal x = lay.lineAt(li).cursorToX(c);
        c = lay.lineAt(ni).xToCursor(x);
    };

    if (e->matches(QKeySequence::Paste)) {
        const QString clip = QGuiApplication::clipboard()->text();
        t.insert(c, clip);
        c += clip.size();
    } else switch (e->key()) {
    case Qt::Key_Escape: commitShape(); return true;
    case Qt::Key_Return: case Qt::Key_Enter:
        if (ctrl) { commitShape(); return true; }
        t.insert(c, QLatin1Char('\n')); ++c;
        break;
    case Qt::Key_Backspace: if (c > 0) { t.remove(c - 1, 1); --c; } break;
    case Qt::Key_Delete: if (c < t.size()) t.remove(c, 1); break;
    case Qt::Key_Left: c = qMax(0, c - 1); break;
    case Qt::Key_Right: c = qMin(t.size(), c + 1); break;
    case Qt::Key_Up: lineMove(-1); break;
    case Qt::Key_Down: lineMove(1); break;
    case Qt::Key_Home: {
        layoutText(lay, m_obj);
        const QTextLine l = lay.lineForTextPosition(c);
        c = l.isValid() ? l.textStart() : 0;
        break;
    }
    case Qt::Key_End: {
        layoutText(lay, m_obj);
        const QTextLine l = lay.lineForTextPosition(c);
        c = l.isValid() ? l.textStart() + l.textLength() - (l.textStart() + l.textLength() < t.size() ? 1 : 0) : t.size();
        break;
    }
    default: {
        const QString s = e->text();
        if (ctrl || s.isEmpty() || !s.at(0).isPrint()) return false;
        t.insert(c, s);
        c += s.size();
        break;
    }
    }
    {   // a caixa cresce para baixo conforme o texto aumenta (como no Paint); nunca encolhe sozinha
        layoutText(lay, m_obj);
        qreal total = 0;
        if (lay.lineCount() > 0) { const QTextLine l = lay.lineAt(lay.lineCount() - 1); total = l.y() + l.height(); }
        if (total > 2 * m_obj.hh) {
            const qreal nhh = total / 2;
            QTransform r; r.rotate(m_obj.rot);
            m_obj.center += r.map(QPointF(0, nhh - m_obj.hh));
            m_obj.hh = nhh;
        }
    }
    update();
    return true;
}

bool PaintCanvas::event(QEvent *e)
{
    // sem isso, atalhos de uma letra (ferramentas) roubariam as teclas digitadas no texto
    if (e->type() == QEvent::ShortcutOverride && textEditing()) {
        auto *k = static_cast<QKeyEvent *>(e);
        const bool ctrl = k->modifiers() & (Qt::ControlModifier | Qt::AltModifier);
        const bool plain = !k->text().isEmpty() && k->text().at(0).isPrint() && !ctrl;
        switch (k->key()) {
        case Qt::Key_Backspace: case Qt::Key_Delete: case Qt::Key_Left: case Qt::Key_Right:
        case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_Home: case Qt::Key_End:
        case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Escape:
            e->accept();
            return true;
        default:
            if (plain || k->matches(QKeySequence::Paste)) { e->accept(); return true; }
        }
    }
    return QWidget::event(e);
}
