// Seleção: retangular e livre, mover (Ctrl copia), alças de redimensionamento,
// modo transparente, transformações (espelhar, girar, inclinar) e área de transferência.
#include "PaintCanvas.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace {

inline QPoint floorPoint(const QPointF &p) { return QPoint(qFloor(p.x()), qFloor(p.y())); }

// índices das alças: 0 TL, 1 T, 2 TR, 3 R, 4 BR, 5 B, 6 BL, 7 L
constexpr int kHX[8] = {-1, 0, 1, 1, 1, 0, -1, -1};
constexpr int kHY[8] = {-1, -1, -1, 0, 1, 1, 1, 0};

// pixels com a cor do fundo ficam transparentes (como a "seleção transparente" do Paint)
QImage keyOut(const QImage &src, QRgb bg)
{
    QImage out = src.convertToFormat(QImage::Format_ARGB32);
    const QRgb key = bg & 0x00ffffff;
    for (int y = 0; y < out.height(); ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x)
            if ((row[x] & 0x00ffffff) == key) row[x] = 0;
    }
    return out.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

} // namespace

QRect PaintCanvas::selectionRect() const
{
    return m_selFloating ? QRect(m_floatPos, m_floatImage.size()) : m_selRect;
}

QPoint PaintCanvas::clampToImage(const QPoint &p) const
{
    return QPoint(qBound(0, p.x(), m_image.width() - 1), qBound(0, p.y(), m_image.height() - 1));
}

void PaintCanvas::setHasSelection(bool on)
{
    if (m_hasSel == on) return;
    m_hasSel = on;
    emit selectionChanged(on);
}

bool PaintCanvas::selectionContains(const QPoint &pix) const
{
    if (!selectionRect().contains(pix)) return false;
    return m_selPath.isEmpty() || m_selPath.contains(QPointF(pix) + QPointF(0.5, 0.5));
}

QPointF PaintCanvas::selectionHandleWidget(int i) const
{
    const QRect r = selectionRect();
    const QRectF wr(toWidget(r.topLeft()), QSizeF(r.size()) * m_zoom);
    return QPointF(wr.center().x() + kHX[i] * wr.width() / 2, wr.center().y() + kHY[i] * wr.height() / 2);
}

int PaintCanvas::selectionHandleAt(const QPointF &wp) const
{
    if (!m_hasSel || m_selDrag == SelDrag::Defining) return -1;
    for (int i = 0; i < 8; ++i) {
        const QPointF h = selectionHandleWidget(i);
        if (std::abs(wp.x() - h.x()) <= 6 && std::abs(wp.y() - h.y()) <= 6) return i;
    }
    return -1;
}

void PaintCanvas::selectionHover(const QPointF &wp, const QPoint &pix)
{
    const int h = selectionHandleAt(wp);
    if (h >= 0) {
        const int sx = kHX[h], sy = kHY[h];
        setCursor(sx == 0 ? Qt::SizeVerCursor : sy == 0 ? Qt::SizeHorCursor
                  : (sx == sy ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor));
    } else {
        setCursor(m_hasSel && selectionContains(pix) ? Qt::SizeAllCursor : Qt::CrossCursor);
    }
}

// ------------------------------------------------------------ interação

void PaintCanvas::selectionPress(const QPointF &wp, const QPointF &ip)
{
    const QPoint pix = floorPoint(ip);
    if (m_hasSel) {
        const int h = selectionHandleAt(wp);
        if (h >= 0) {
            m_selDrag = SelDrag::Resizing;
            m_selHandle = h;
            m_resizeRect = selectionRect();
            m_resizeSrc = QImage();                  // capturada no primeiro movimento
            return;
        }
        if (selectionContains(pix)) {
            m_selDrag = SelDrag::Moving;
            m_moveOffset = pix - selectionRect().topLeft();
            m_copyOnLift = m_mods & Qt::ControlModifier;
            return;
        }
    }
    commitSelection();
    m_selDrag = SelDrag::Defining;
    m_selAnchor = clampToImage(pix);
    m_selPath = QPainterPath();
    m_freePts.clear();
    if (m_tool == Tool::SelectFree) m_freePts << QPointF(m_selAnchor) + QPointF(0.5, 0.5);
    m_selRect = QRect(m_selAnchor, QSize(1, 1));
    m_hasSel = true;   // sem emitir: só confirmamos ao soltar o mouse
    update();
}

void PaintCanvas::selectionMove(const QPoint &pix)
{
    if (m_selDrag == SelDrag::Defining) {
        if (m_tool == Tool::SelectFree) {
            const QPoint c = clampToImage(pix);
            const QPointF pt = QPointF(c) + QPointF(0.5, 0.5);
            if (m_freePts.isEmpty() || m_freePts.last() != pt) m_freePts << pt;
            QPolygonF poly(m_freePts);
            m_selRect = poly.boundingRect().toAlignedRect().intersected(m_image.rect());
        } else {
            m_selRect = QRect(m_selAnchor, clampToImage(pix)).normalized();
        }
        update();
    } else if (m_selDrag == SelDrag::Moving) {
        const QPoint np = pix - m_moveOffset;
        if (!m_selFloating) {
            if (np == m_selRect.topLeft()) return;
            liftSelection(m_copyOnLift);   // só levanta os pixels no primeiro movimento real
        }
        if (!m_selPath.isEmpty()) m_selPath.translate(QPointF(np - m_floatPos));
        m_floatPos = np;
        m_selRect = QRect(np, m_floatImage.size());
        update();
    } else if (m_selDrag == SelDrag::Resizing) {
        if (m_resizeSrc.isNull()) {
            if (!m_selFloating) liftSelection(false);
            m_resizeSrc = m_floatSrc;
            m_resizeRect = QRect(m_floatPos, m_floatSrc.size());
        }
        const QRect r0 = m_resizeRect;
        const int sx = kHX[m_selHandle], sy = kHY[m_selHandle];
        int l = r0.left(), t = r0.top(), r = r0.right() + 1, b = r0.bottom() + 1;
        if (sx < 0) l = qMin(pix.x(), r - 1); else if (sx > 0) r = qMax(pix.x() + 1, l + 1);
        if (sy < 0) t = qMin(pix.y(), b - 1); else if (sy > 0) b = qMax(pix.y() + 1, t + 1);
        if ((m_mods & Qt::ShiftModifier) && sx != 0 && sy != 0) {       // canto + Shift: proporcional
            const qreal k = qMax(qreal(r - l) / r0.width(), qreal(b - t) / r0.height());
            const int w = qMax(1, qRound(r0.width() * k)), h = qMax(1, qRound(r0.height() * k));
            if (sx < 0) l = r - w; else r = l + w;
            if (sy < 0) t = b - h; else b = t + h;
        }
        const QSize ns(r - l, b - t);
        setFloat(m_resizeSrc.scaled(ns, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        m_floatPos = QPoint(l, t);
        m_selRect = QRect(m_floatPos, ns);
        m_selPath = QPainterPath();
        update();
    }
}

void PaintCanvas::selectionRelease()
{
    if (m_selDrag == SelDrag::Defining) {
        bool valid = m_selRect.width() > 1 || m_selRect.height() > 1;
        if (m_tool == Tool::SelectFree) {
            valid = m_freePts.size() >= 3 && valid;
            if (valid) {
                QPainterPath path;
                path.addPolygon(QPolygonF(m_freePts));
                path.closeSubpath();
                m_selPath = path;
            }
            m_freePts.clear();
        }
        if (!valid) { m_selRect = QRect(); m_selPath = QPainterPath(); }
        m_hasSel = !valid;               // força a emissão correta abaixo
        setHasSelection(valid);
        update();
    }
    m_selDrag = SelDrag::None;
    m_resizeSrc = QImage();
}

// -------------------------------------------------------- flutuante

QImage PaintCanvas::maskedSelectionCopy() const
{
    QImage src = m_image.copy(m_selRect);
    if (!m_selPath.isEmpty()) {
        QImage mask(m_selRect.size(), QImage::Format_ARGB32_Premultiplied);
        mask.fill(Qt::transparent);
        {
            QPainter mp(&mask);
            mp.translate(-m_selRect.topLeft());
            mp.setPen(Qt::NoPen);
            mp.setBrush(Qt::black);
            mp.drawPath(m_selPath);
        }
        QPainter sp(&src);
        sp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        sp.drawImage(0, 0, mask);
    }
    return src;
}

void PaintCanvas::setFloat(const QImage &img)
{
    m_floatSrc = img;
    refreshFloat();
}

void PaintCanvas::refreshFloat()
{
    m_floatImage = m_selTransparent ? keyOut(m_floatSrc, m_selBg) : m_floatSrc;
}

void PaintCanvas::setSelectionTransparent(bool on)
{
    if (m_selTransparent == on) return;
    m_selTransparent = on;
    if (m_selFloating) {
        m_selBg = m_secondary.rgba();
        refreshFloat();
        update();
    }
}

void PaintCanvas::liftSelection(bool copyOnly)
{
    m_preLift = m_image;
    const QImage src = maskedSelectionCopy();
    if (!copyOnly) {
        QPainter p(&m_image);
        p.setPen(Qt::NoPen);
        if (m_selFillBg) {
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.setBrush(m_secondary);
        } else {
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.setBrush(Qt::black);
        }
        if (m_selPath.isEmpty()) p.drawRect(m_selRect); else p.drawPath(m_selPath);
    }
    m_selBg = m_secondary.rgba();
    setFloat(src);
    m_floatPos = m_selRect.topLeft();
    m_selFloating = true;
}

void PaintCanvas::commitSelection()
{
    if (!m_selFloating) return;
    {
        QPainter p(&m_image);
        p.drawImage(m_floatPos, m_floatImage);
    }
    m_selRect = QRect(m_floatPos, m_floatImage.size());
    m_selFloating = false;
    m_floatImage = QImage();
    m_floatSrc = QImage();
    pushUndo(m_preLift);
    m_preLift = QImage();
    update();
}

QImage PaintCanvas::selectionImage() const
{
    if (m_selFloating) return m_floatImage;
    if (m_hasSel) return maskedSelectionCopy();
    return QImage();
}

void PaintCanvas::transformSelection(const std::function<QImage(const QImage &)> &fn)
{
    if (!m_hasSel || m_mouseDown) return;
    if (!m_selFloating) liftSelection(false);
    const QPointF c = QRectF(m_floatPos, QSizeF(m_floatSrc.size())).center();
    const QImage n = fn(m_floatSrc);
    if (n.isNull()) return;
    setFloat(n);
    m_floatPos = QPoint(qRound(c.x() - n.width() / 2.0), qRound(c.y() - n.height() / 2.0));
    m_selRect = QRect(m_floatPos, n.size());
    m_selPath = QPainterPath();
    update();
}

// ---------------------------------------------------------- comandos

void PaintCanvas::selectAll()
{
    setTool(Tool::SelectRect);
    commitSelection();
    m_selPath = QPainterPath();
    m_selRect = m_image.rect();
    setHasSelection(true);
    update();
}

void PaintCanvas::deselect()
{
    commitSelection();
    m_selRect = QRect();
    m_selPath = QPainterPath();
    setHasSelection(false);
    update();
}

void PaintCanvas::copy()
{
    const QImage img = selectionImage();
    if (!img.isNull()) QGuiApplication::clipboard()->setImage(img);
}

void PaintCanvas::cut()
{
    copy();
    deleteSelection();
}

void PaintCanvas::deleteSelection()
{
    if (m_obj.active) { cancelShape(); return; }      // Delete descarta a forma em edição
    if (!m_hasSel || m_mouseDown) return;
    if (m_selFloating) {
        pushUndo(m_preLift);
        m_preLift = QImage();
        m_floatImage = QImage();
        m_floatSrc = QImage();
        m_selFloating = false;
    } else {
        const QImage snapshot = m_image;
        {
            QPainter p(&m_image);
            p.setPen(Qt::NoPen);
            p.setCompositionMode(m_selFillBg ? QPainter::CompositionMode_Source : QPainter::CompositionMode_Clear);
            p.setBrush(m_selFillBg ? QBrush(m_secondary) : QBrush(Qt::black));
            if (m_selPath.isEmpty()) p.drawRect(m_selRect); else p.drawPath(m_selPath);
        }
        pushUndo(snapshot);
    }
    m_selRect = QRect();
    m_selPath = QPainterPath();
    setHasSelection(false);
    update();
}

void PaintCanvas::paste()
{
    if (m_mouseDown) return;
    if (textEditing()) {                                  // Ctrl+V dentro da caixa de texto cola texto
        const QString clip = QGuiApplication::clipboard()->text();
        m_obj.text.insert(m_obj.caret, clip);
        m_obj.caret += clip.size();
        update();
        return;
    }
    insertImage(QGuiApplication::clipboard()->image());
}

void PaintCanvas::insertImage(const QImage &clip)
{
    if (m_mouseDown || clip.isNull()) return;
    QImage img = clip.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    setTool(Tool::SelectRect);
    finishPending();
    commitSelection();
    if (img.width() > m_image.width() || img.height() > m_image.height())
        resizeCanvas(m_image.size().expandedTo(img.size()));   // amplia a tela se preciso

    const QPointF tl = toImage(QPointF(0, 0));
    const QPoint pos(qBound(0, qCeil(tl.x()), qMax(0, m_image.width() - img.width())),
                     qBound(0, qCeil(tl.y()), qMax(0, m_image.height() - img.height())));
    m_preLift = m_image;
    m_selBg = m_secondary.rgba();
    m_selPath = QPainterPath();
    setFloat(img);
    m_floatPos = pos;
    m_selFloating = true;
    m_selRect = QRect(pos, img.size());
    setHasSelection(true);
    update();
}

void PaintCanvas::cropToSelection()
{
    if (!m_hasSel || m_mouseDown) return;
    commitSelection();
    const QRect r = m_selRect.intersected(m_image.rect());
    if (r.isEmpty()) return;
    applyImageChange(m_image.copy(r));
}

// ------------------------------------------------------------ desenho

void PaintCanvas::paintSelectionOverlay(QPainter &p) const
{
    if (!m_hasSel) return;
    p.save();
    QPen dash(Qt::black, 1, Qt::CustomDashLine);
    dash.setDashPattern({4, 4});

    if (m_selDrag == SelDrag::Defining && m_tool == Tool::SelectFree) {
        QPolygonF poly;
        for (const QPointF &pt : m_freePts) poly << toWidget(pt);
        p.setPen(QPen(Qt::white, 1));
        p.drawPolyline(poly);
        p.setPen(dash);
        p.drawPolyline(poly);
        p.restore();
        return;
    }

    auto outline = [&](auto &&draw) {
        p.setPen(QPen(Qt::white, 1));
        draw();
        p.setPen(dash);
        draw();
    };
    p.setBrush(Qt::NoBrush);
    if (!m_selPath.isEmpty()) {
        QTransform t;
        t.translate(m_offset.x(), m_offset.y());
        t.scale(m_zoom, m_zoom);
        const QPainterPath wp = t.map(m_selPath);
        outline([&] { p.drawPath(wp); });
    }
    const QRect sr = selectionRect();
    const QRectF wr(toWidget(sr.topLeft()), QSizeF(sr.size()) * m_zoom);
    if (m_selPath.isEmpty() || m_selDrag == SelDrag::Resizing)
        outline([&] { p.drawRect(wr); });

    if (m_selDrag != SelDrag::Defining) {                  // alças de redimensionamento
        p.setPen(QPen(Qt::black, 1));
        p.setBrush(Qt::white);
        for (int i = 0; i < 8; ++i) {
            const QPointF h = selectionHandleWidget(i);
            p.drawRect(QRectF(h.x() - 3, h.y() - 3, 6, 6));
        }
    }
    p.restore();
}
