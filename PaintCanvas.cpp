#include "PaintCanvas.h"

#include <QFileInfo>
#include <QImageReader>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QtMath>

#include <cmath>

namespace {
constexpr int kMaxUndoSteps = 64;
constexpr qint64 kMaxUndoBytes = 768LL * 1024 * 1024;
constexpr qreal kMinZoom = 0.05;
constexpr qreal kMaxZoom = 64.0;

// QImage::mirrored() foi substituída por flipped() (Qt 6.9+) e marcada como obsoleta depois.
QImage flippedImage(const QImage &img, bool horizontal, bool vertical)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    Qt::Orientations o;
    if (horizontal) o |= Qt::Horizontal;
    if (vertical) o |= Qt::Vertical;
    return img.flipped(o);
#else
    return img.mirrored(horizontal, vertical);
#endif
}
}

PaintCanvas::PaintCanvas(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_TabletTracking, true);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(240, 180);

    m_font = font();
    m_font.setPixelSize(32);

    // tabuleiro de transparência (16x16, quadrados de 8)
    m_checker = QPixmap(16, 16);
    m_checker.fill(QColor(255, 255, 255));
    {
        QPainter p(&m_checker);
        p.fillRect(0, 0, 8, 8, QColor(204, 204, 204));
        p.fillRect(8, 8, 8, 8, QColor(204, 204, 204));
    }

    m_airTimer.setInterval(25);
    connect(&m_airTimer, &QTimer::timeout, this, [this] {
        if (m_stroking && m_mouseDown && m_tool == Tool::Airbrush) {
            const qreal r = qMax(2.0, m_brushSize * 0.75);
            compositeRegion(sprayAt(m_lastPos, r));
        }
    });

    m_image = QImage(1024, 640, QImage::Format_ARGB32_Premultiplied);
    m_image.fill(Qt::transparent);
    ensureLayer();
    updateCursor();
}

// ------------------------------------------------------------------ setters

void PaintCanvas::setTool(Tool t)
{
    if (t == m_tool)
        return;
    finishPending();                        // confirma a forma em edição (a criação incompleta é descartada)
    if (isSelectTool(m_tool)) {
        commitSelection();
        m_selRect = QRect();
    m_selPath = QPainterPath();
        setHasSelection(false);
    }
    m_tool = t;
    updateCursor();
    updateCursorOverlay();
    update();
    emit toolChanged(t);
}

void PaintCanvas::setPrimaryColor(const QColor &c)
{
    if (c == m_primary) return;
    m_primary = c;
    if (m_obj.active) { (m_obj.swapped ? m_obj.fill : m_obj.outline) = c; update(); }
    emit primaryColorChanged(c);
}

void PaintCanvas::setSecondaryColor(const QColor &c)
{
    if (c == m_secondary) return;
    m_secondary = c;
    if (m_obj.active) { (m_obj.swapped ? m_obj.outline : m_obj.fill) = c; update(); }
    emit secondaryColorChanged(c);
}

void PaintCanvas::swapColors()
{
    const QColor a = m_primary, b = m_secondary;
    setPrimaryColor(b);
    setSecondaryColor(a);
}

void PaintCanvas::setBrushSize(int s)
{
    m_brushSize = qBound(1, s, 500);
    if (m_obj.active) { m_obj.width = m_brushSize; update(); }
    updateCursorOverlay();
}
void PaintCanvas::setOpacity(qreal o)
{
    m_opacity = qBound(0.01, o, 1.0);
    if (m_obj.active) { m_obj.opacity = m_opacity; update(); }
}
void PaintCanvas::setHardness(qreal h) { m_hardness = qBound(0.0, h, 1.0); }
void PaintCanvas::setAntialiasing(bool on) { m_antialias = on; if (m_obj.active) { m_obj.aa = on; update(); } }
void PaintCanvas::setTipShape(TipShape s) { m_tipShape = s; updateCursorOverlay(); }
void PaintCanvas::setTipAspect(qreal a) { m_tipAspect = qBound(0.05, a, 1.0); updateCursorOverlay(); }
void PaintCanvas::setTipAngle(qreal d) { m_tipAngle = d; updateCursorOverlay(); }
void PaintCanvas::setTipFollowsStroke(bool on) { m_tipFollow = on; updateCursorOverlay(); }
void PaintCanvas::setShapeFill(ShapeFill f) { m_shapeFill = f; if (m_obj.active) { m_obj.fillMode = f; update(); } }
void PaintCanvas::setLineStyle(Qt::PenStyle s) { m_lineStyle = s; if (m_obj.active) { m_obj.style = s; update(); } }
void PaintCanvas::setCornerRadius(int r) { m_cornerRadius = qMax(0, r); if (m_obj.active) { m_obj.corner = m_cornerRadius; update(); } }
void PaintCanvas::setPolygonSides(int n) { m_polySides = qBound(3, n, 64); if (m_obj.active) { m_obj.sides = m_polySides; update(); } }
void PaintCanvas::setStarPoints(int n) { m_starPoints = qBound(3, n, 64); if (m_obj.active) { m_obj.starPts = m_starPoints; update(); } }
void PaintCanvas::setStarInnerRatio(qreal r) { m_starInner = qBound(0.05, r, 0.95); if (m_obj.active) { m_obj.inner = m_starInner; update(); } }
void PaintCanvas::setFillTolerance(int t) { m_tolerance = qBound(0, t, 255); }
void PaintCanvas::setFillContiguous(bool on) { m_contiguous = on; }
void PaintCanvas::setPressureEnabled(bool on) { m_pressureEnabled = on; }
void PaintCanvas::setGridVisible(bool on) { m_grid = on; update(); }
void PaintCanvas::setGridSpacing(int px) { m_gridStep = qMax(1, px); update(); }
void PaintCanvas::setGridColor(const QColor &c) { m_gridColor = c; update(); }
void PaintCanvas::setGridMinZoom(qreal z) { m_gridMinZoom = qMax(0.1, z); update(); }

void PaintCanvas::setModified(bool m)
{
    if (m == m_modified) return;
    m_modified = m;
    emit modifiedChanged(m);
}

// ---------------------------------------------------------------- documento

QImage PaintCanvas::image() const
{
    QImage out = m_image;
    if (m_selFloating) {
        QPainter p(&out);
        p.drawImage(m_floatPos, m_floatImage);
    }
    if (m_obj.active && m_obj.editing) rasterizeShapeObj(out, m_obj);   // a forma ainda editável também faz parte da imagem
    return out;
}

void PaintCanvas::setImage(const QImage &img)
{
    if (img.isNull()) return;
    resetInteractionState();
    m_image = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    m_undo.clear();
    m_redo.clear();
    imageReplaced();
    setModified(false);
}

void PaintCanvas::newImage(const QSize &size, const QColor &fill)
{
    resetInteractionState();
    m_image = QImage(size.expandedTo(QSize(1, 1)), QImage::Format_ARGB32_Premultiplied);
    m_image.fill(fill);
    m_undo.clear();
    m_redo.clear();
    imageReplaced();
    setModified(false);
}

bool PaintCanvas::loadFromFile(const QString &path, QString *error)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull()) {
        if (error) *error = reader.errorString();
        return false;
    }
    setImage(img);
    return true;
}

bool PaintCanvas::saveToFile(const QString &path, QString *error)
{
    QImage out = image();
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg") || ext == QLatin1String("bmp")) {
        QImage flat(out.size(), QImage::Format_RGB32);   // sem alpha: achata sobre branco
        flat.fill(Qt::white);
        QPainter p(&flat);
        p.drawImage(0, 0, out);
        p.end();
        out = flat;
    }
    if (!out.save(path)) {
        if (error) *error = tr("Não foi possível gravar o arquivo (formato ou permissão).");
        return false;
    }
    return true;
}

void PaintCanvas::ensureLayer()
{
    if (m_layer.size() != m_image.size()) {
        m_layer = QImage(m_image.size(), QImage::Format_ARGB32_Premultiplied);
        m_layer.fill(Qt::transparent);
    }
}

void PaintCanvas::imageReplaced()
{
    m_wet = QImage();
    m_layer = QImage();
    ensureLayer();
    m_pendingFit = true;
    m_pendingShrink = true;
    zoomFit(true);
    emit imageSizeChanged(m_image.size());
    emit historyChanged();
    update();
}

void PaintCanvas::resetInteractionState()
{
    m_airTimer.stop();
    m_mouseDown = false;
    m_panning = false;
    m_stroking = false;
    m_base = QImage();
    m_strokeBounds = QRect();
    m_obj = ShapeObj();
    m_shapeOp = ShapeOp::None;
    m_selFloating = false;
    m_floatImage = QImage();
    m_preLift = QImage();
    m_selDrag = SelDrag::None;
    m_selRect = QRect();
    m_selPath = QPainterPath();
    setHasSelection(false);
}

// ---------------------------------------------------------------- histórico

void PaintCanvas::pushUndo(const QImage &before)
{
    m_undo.push_back(before);
    m_redo.clear();
    trimUndo();
    setModified(true);
    emit historyChanged();
}

void PaintCanvas::trimUndo()
{
    auto total = [this] {
        qint64 b = 0;
        for (const QImage &i : std::as_const(m_undo)) b += i.sizeInBytes();
        return b;
    };
    while (m_undo.size() > kMaxUndoSteps || (m_undo.size() > 1 && total() > kMaxUndoBytes))
        m_undo.removeFirst();
}

void PaintCanvas::afterHistoryChange()
{
    m_wet = QImage();
    const QSize old = m_layer.size();
    ensureLayer();
    m_selRect = QRect();
    m_selPath = QPainterPath();
    setHasSelection(false);
    clampOffset();
    if (old != m_image.size())
        emit imageSizeChanged(m_image.size());
    setModified(true);
    emit historyChanged();
    update();
}

void PaintCanvas::undo()
{
    if (m_mouseDown) return;
    if (m_fp.active) { cancelFilterPreview(); return; }
    if (hasPendingShape()) { cancelPending(); return; }
    commitSelection();
    if (m_undo.isEmpty()) return;
    m_redo.push_back(m_image);
    m_image = m_undo.takeLast();
    afterHistoryChange();
}

void PaintCanvas::redo()
{
    if (m_mouseDown) return;
    if (hasPendingShape()) cancelPending();
    commitSelection();
    if (m_redo.isEmpty()) return;
    m_undo.push_back(m_image);
    m_image = m_redo.takeLast();
    afterHistoryChange();
}

void PaintCanvas::applyImageChange(const QImage &img)
{
    const QImage snapshot = m_image;
    const QSize old = m_image.size();
    m_image = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    pushUndo(snapshot);
    m_wet = QImage();
    ensureLayer();
    m_selRect = QRect();
    m_selPath = QPainterPath();
    setHasSelection(false);
    clampOffset();
    if (old != m_image.size())
        emit imageSizeChanged(m_image.size());
    update();
}

void PaintCanvas::filterRegion(const std::function<void(QImage &)> &fn)
{
    if (m_mouseDown) return;
    finishPending();
    commitSelection();
    const QRect r = m_hasSel ? m_selRect.intersected(m_image.rect()) : m_image.rect();
    if (r.isEmpty()) return;
    const QImage snapshot = m_image;
    QImage part = m_image.copy(r).convertToFormat(QImage::Format_ARGB32);
    fn(part);
    part = part.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    {
        QPainter p(&m_image);
        if (m_hasSel && !m_selPath.isEmpty()) p.setClipPath(m_selPath);     // seleção livre: só dentro do contorno
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(r.topLeft(), part);
    }
    pushUndo(snapshot);
    update();
}

void PaintCanvas::clearImage()
{
    if (m_mouseDown) return;
    finishPending();
    commitSelection();
    QImage blank(m_image.size(), QImage::Format_ARGB32_Premultiplied);
    blank.fill(Qt::transparent);
    applyImageChange(blank);
}

void PaintCanvas::flipHorizontal()
{
    if (m_mouseDown) return;
    finishPending();
    if (m_hasSel) { transformSelection([](const QImage &i) { return flippedImage(i, true, false); }); return; }
    applyImageChange(flippedImage(m_image, true, false));
}

void PaintCanvas::flipVertical()
{
    if (m_mouseDown) return;
    finishPending();
    if (m_hasSel) { transformSelection([](const QImage &i) { return flippedImage(i, false, true); }); return; }
    applyImageChange(flippedImage(m_image, false, true));
}

void PaintCanvas::rotate90(bool clockwise)
{
    if (m_mouseDown) return;
    finishPending();
    QTransform t;
    t.rotate(clockwise ? 90 : -90);
    if (m_hasSel) { transformSelection([t](const QImage &i) { return i.transformed(t, Qt::FastTransformation); }); return; }
    applyImageChange(m_image.transformed(t, Qt::FastTransformation));
}

void PaintCanvas::rotate180()
{
    if (m_mouseDown) return;
    finishPending();
    if (m_hasSel) { transformSelection([](const QImage &i) { return flippedImage(i, true, true); }); return; }
    applyImageChange(flippedImage(m_image, true, true));
}

void PaintCanvas::rotateSelection(qreal degrees)
{
    if (!m_hasSel || m_mouseDown) return;
    QTransform t;
    t.rotate(degrees);
    transformSelection([t](const QImage &i) { return i.transformed(t, Qt::SmoothTransformation); });
}

void PaintCanvas::scaleSelection(const QSize &size)
{
    if (!m_hasSel || m_mouseDown || size.isEmpty()) return;
    transformSelection([size](const QImage &i) { return i.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation); });
}

void PaintCanvas::skew(qreal horizontalDeg, qreal verticalDeg)
{
    if (m_mouseDown) return;
    finishPending();
    QTransform t;
    t.shear(std::tan(qDegreesToRadians(horizontalDeg)), std::tan(qDegreesToRadians(verticalDeg)));
    if (m_hasSel) { transformSelection([t](const QImage &i) { return i.transformed(t, Qt::SmoothTransformation); }); return; }
    commitSelection();
    applyImageChange(m_image.transformed(t, Qt::SmoothTransformation));
}

void PaintCanvas::invertColors()
{
    filterRegion([](QImage &img) { img.invertPixels(QImage::InvertRgb); });
}

void PaintCanvas::grayscale()
{
    filterRegion([](QImage &img) {
        for (int y = 0; y < img.height(); ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                const int g = qGray(row[x]);
                row[x] = qRgba(g, g, g, qAlpha(row[x]));
            }
        }
    });
}

void PaintCanvas::resizeCanvas(const QSize &size)
{
    if (m_mouseDown || size.isEmpty()) return;
    finishPending();
    commitSelection();
    QImage out(size, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    {
        QPainter p(&out);
        p.drawImage(0, 0, m_image);
    }
    applyImageChange(out);
}

void PaintCanvas::scaleImage(const QSize &size)
{
    if (m_mouseDown || size.isEmpty()) return;
    finishPending();
    commitSelection();
    applyImageChange(m_image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
}

// ------------------------------------------------------------------- vista

QRect PaintCanvas::widgetRectFor(const QRect &r) const
{
    return QRectF(toWidget(r.topLeft()), QSizeF(r.size()) * m_zoom)
        .toAlignedRect().adjusted(-2, -2, 2, 2);
}

void PaintCanvas::clampOffset()
{
    const qreal sw = m_image.width() * m_zoom, sh = m_image.height() * m_zoom;
    const qreal m = 32;
    qreal x = m_offset.x(), y = m_offset.y();
    if (sw + 2 * m <= width()) x = (width() - sw) / 2;
    else x = qBound(width() - sw - m, x, m);
    if (sh + 2 * m <= height()) y = (height() - sh) / 2;
    else y = qBound(height() - sh - m, y, m);
    m_offset = QPointF(std::round(x), std::round(y));
}

void PaintCanvas::zoomAt(qreal z, const QPointF &anchor)
{
    z = qBound(kMinZoom, z, kMaxZoom);
    const QPointF ip = toImage(anchor);
    m_zoom = z;
    m_offset = anchor - ip * m_zoom;
    clampOffset();
    emit zoomChanged(m_zoom);
    updateCursorOverlay();
    update();
}

void PaintCanvas::setZoom(qreal z) { zoomAt(z, QPointF(width() / 2.0, height() / 2.0)); }
void PaintCanvas::zoomIn()  { setZoom(m_zoom * 1.25); }
void PaintCanvas::zoomOut() { setZoom(m_zoom / 1.25); }
void PaintCanvas::zoomActual() { setZoom(1.0); }

void PaintCanvas::zoomFit(bool onlyShrink)
{
    if (width() < 80 || height() < 80) {
        m_pendingFit = true;
        m_pendingShrink = onlyShrink;
        return;
    }
    const qreal margin = 24;
    qreal z = qMin((width() - 2 * margin) / m_image.width(), (height() - 2 * margin) / m_image.height());
    if (onlyShrink) z = qMin(z, 1.0);
    m_zoom = qBound(kMinZoom, z, kMaxZoom);
    m_offset = QPointF((width() - m_image.width() * m_zoom) / 2, (height() - m_image.height() * m_zoom) / 2);
    clampOffset();
    emit zoomChanged(m_zoom);
    update();
}

void PaintCanvas::resizeEvent(QResizeEvent *e)
{
    if (m_pendingFit) {
        m_pendingFit = false;
        zoomFit(m_pendingShrink);
    } else if (e->oldSize().isValid()) {
        m_offset += QPointF(width() - e->oldSize().width(), height() - e->oldSize().height()) / 2;
    }
    clampOffset();
    QWidget::resizeEvent(e);
}

void PaintCanvas::updateCursor()
{
    if (m_panning) setCursor(Qt::ClosedHandCursor);
    else if (m_spaceHeld) setCursor(Qt::OpenHandCursor);
    else if (m_tool == Tool::Text) setCursor(Qt::IBeamCursor);
    else setCursor(Qt::CrossCursor);
}

bool PaintCanvas::usesBrushCursor() const
{
    switch (m_tool) {
    case Tool::Pencil: case Tool::Brush: case Tool::Marker: case Tool::Calligraphy:
    case Tool::Airbrush: case Tool::Eraser:
    case Tool::Oil: case Tool::Crayon: case Tool::Graphite: case Tool::Charcoal: case Tool::Watercolor:
        return true;
    default:
        return false;
    }
}

bool PaintCanvas::usesTip() const
{
    switch (m_tool) {
    case Tool::Brush: case Tool::Marker: case Tool::Eraser: case Tool::Oil:
    case Tool::Crayon: case Tool::Graphite: case Tool::Charcoal: case Tool::Watercolor:
        return true;
    default:
        return false;
    }
}

qreal PaintCanvas::brushDiameter() const
{
    return m_tool == Tool::Airbrush ? m_brushSize * 1.5 : qreal(m_brushSize);
}

QRect PaintCanvas::cursorOverlayRect() const
{
    if (!m_hasHover || m_panning || m_spaceHeld || !usesBrushCursor()) return QRect();
    const qreal d = brushDiameter() * m_zoom * (usesTip() ? 1.42 : 1.0);
    if (d < 3) return QRect();
    const QPointF c = toWidget(m_hover);
    return QRectF(c.x() - d / 2 - 3, c.y() - d / 2 - 3, d + 6, d + 6).toAlignedRect();
}

void PaintCanvas::updateCursorOverlay()
{
    const QRect now = cursorOverlayRect();
    if (!m_lastCursorRect.isNull()) update(m_lastCursorRect);
    if (!now.isNull()) update(now);
    m_lastCursorRect = now;
}

// ------------------------------------------------------------------- pintura

void PaintCanvas::paintEvent(QPaintEvent *ev)
{
    QPainter p(this);
    p.fillRect(ev->rect(), m_workspace.isValid() ? m_workspace : palette().window().color().darker(135));

    const QRectF imgF(m_offset, QSizeF(m_image.size()) * m_zoom);
    const QRect imgRect = imgF.toAlignedRect();
    p.fillRect(imgRect.translated(3, 3), QColor(0, 0, 0, 60));

    const QRect clip = ev->rect().intersected(imgRect);
    if (!clip.isEmpty()) {
        p.save();
        p.setClipRect(clip);
        p.drawTiledPixmap(clip, m_checker,
                          QPointF((clip.left() - imgRect.left()) % 16, (clip.top() - imgRect.top()) % 16));

        const int sx = qFloor((clip.left() - m_offset.x()) / m_zoom);
        const int sy = qFloor((clip.top() - m_offset.y()) / m_zoom);
        const int ex = qCeil((clip.right() + 1 - m_offset.x()) / m_zoom);
        const int ey = qCeil((clip.bottom() + 1 - m_offset.y()) / m_zoom);
        const QRect src = QRect(sx, sy, ex - sx, ey - sy).intersected(m_image.rect());
        p.setRenderHint(QPainter::SmoothPixmapTransform, m_zoom < 1.0);
        p.drawImage(QRectF(m_offset.x() + src.x() * m_zoom, m_offset.y() + src.y() * m_zoom,
                           src.width() * m_zoom, src.height() * m_zoom),
                    m_image, QRectF(src));

        paintFilterPreview(p);
        if (m_selFloating) {
            p.drawImage(QRectF(toWidget(m_floatPos), QSizeF(m_floatImage.size()) * m_zoom), m_floatImage);
        }

        if (m_grid && m_zoom >= m_gridMinZoom) {
            p.setPen(QPen(m_gridColor, 0));
            const int x0 = qMax(0, sx), x1 = qMin(m_image.width(), ex);
            const int y0 = qMax(0, sy), y1 = qMin(m_image.height(), ey);
            for (int x = (x0 + m_gridStep - 1) / m_gridStep * m_gridStep; x <= x1; x += m_gridStep) {
                const int wx = qRound(m_offset.x() + x * m_zoom);
                p.drawLine(wx, clip.top(), wx, clip.bottom());
            }
            for (int y = (y0 + m_gridStep - 1) / m_gridStep * m_gridStep; y <= y1; y += m_gridStep) {
                const int wy = qRound(m_offset.y() + y * m_zoom);
                p.drawLine(clip.left(), wy, clip.right(), wy);
            }
        }
        p.restore();
    }

    paintShapeOverlay(p, ev->rect());

    p.setPen(QColor(0, 0, 0, 110));
    p.setBrush(Qt::NoBrush);
    p.drawRect(imgF.adjusted(-0.5, -0.5, 0.5, 0.5));

    paintSelectionOverlay(p);
    if (m_magDrag) {
        const QRectF r = QRectF(m_magStart, m_magEnd).normalized();
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::white, 1));
        p.drawRect(r);
        QPen d(Qt::black, 1, Qt::CustomDashLine);
        d.setDashPattern({4, 4});
        p.setPen(d);
        p.drawRect(r);
    }

    // contorno do pincel
    const QRect cr = cursorOverlayRect();
    if (!cr.isNull()) {
        const qreal d = brushDiameter() * m_zoom;
        const QPointF c = toWidget(m_hover);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(Qt::NoBrush);
        if (usesTip()) {                                  // contorno acompanha a ponta escolhida
            p.setPen(QPen(QColor(0, 0, 0, 200), 1));
            p.drawPolygon(tipPolygon(c, d, tipAngleNow()));
            p.setPen(QPen(QColor(255, 255, 255, 200), 1));
            p.drawPolygon(tipPolygon(c, qMax(1.0, d - 2), tipAngleNow()));
        } else {
            const QRectF r(c.x() - d / 2, c.y() - d / 2, d, d);
            const bool square = (m_tool == Tool::Pencil);
            p.setPen(QPen(QColor(0, 0, 0, 200), 1));
            if (square) p.drawRect(r); else p.drawEllipse(r);
            p.setPen(QPen(QColor(255, 255, 255, 200), 1));
            if (square) p.drawRect(r.adjusted(1, 1, -1, -1)); else p.drawEllipse(r.adjusted(1, 1, -1, -1));
        }
    }
}
