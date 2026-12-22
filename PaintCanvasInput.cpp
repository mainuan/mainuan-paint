#include "PaintCanvas.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QTabletEvent>
#include <QWheelEvent>
#include <QtMath>

#include <cmath>

namespace {
using Tool = PaintCanvas::Tool;

inline QPoint floorPoint(const QPointF &p) { return QPoint(qFloor(p.x()), qFloor(p.y())); }
inline QPointF pixelCenter(const QPointF &p) { return QPointF(std::floor(p.x()) + 0.5, std::floor(p.y()) + 0.5); }

bool isFreehand(Tool t)
{
    switch (t) {
    case Tool::Pencil: case Tool::Brush: case Tool::Marker: case Tool::Calligraphy:
    case Tool::Airbrush: case Tool::Eraser:
    case Tool::Oil: case Tool::Crayon: case Tool::Graphite: case Tool::Charcoal: case Tool::Watercolor:
        return true;
    default:
        return false;
    }
}
} // namespace

// ------------------------------------------------------------ eventos Qt

void PaintCanvas::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    pressAt(e->position(), e->button(), e->modifiers(), 1.0);
    e->accept();
}

void PaintCanvas::mouseMoveEvent(QMouseEvent *e)
{
    moveAt(e->position(), e->modifiers(), 1.0);
    e->accept();
}

void PaintCanvas::mouseReleaseEvent(QMouseEvent *e)
{
    releaseAt(e->position(), e->button(), e->modifiers());
    e->accept();
}

void PaintCanvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (m_tool == Tool::Polygon && m_obj.active && m_obj.polyOpen) {
        closePolygon();    // o primeiro clique do duplo-clique já adicionou o ponto
        e->accept();
        return;
    }
    pressAt(e->position(), e->button(), e->modifiers(), 1.0);
    e->accept();
}

void PaintCanvas::tabletEvent(QTabletEvent *e)
{
    switch (e->type()) {
    case QEvent::TabletPress:
        setFocus();
        pressAt(e->position(), Qt::LeftButton, e->modifiers(), e->pressure());
        break;
    case QEvent::TabletMove:
        moveAt(e->position(), e->modifiers(), e->pressure());
        break;
    case QEvent::TabletRelease:
        releaseAt(e->position(), Qt::LeftButton, e->modifiers());
        break;
    default:
        break;
    }
    e->accept();
}

void PaintCanvas::wheelEvent(QWheelEvent *e)
{
    const QPoint pd = e->pixelDelta(), ad = e->angleDelta();
    if (e->modifiers() & Qt::ControlModifier) {
        const int d = ad.y() != 0 ? ad.y() : pd.y();
        if (d != 0) zoomAt(m_zoom * std::pow(1.0015, d), e->position());
    } else {
        QPointF delta = !pd.isNull() ? QPointF(pd) : QPointF(ad) / 120.0 * 60.0;
        if (e->modifiers() & Qt::ShiftModifier)
            delta = QPointF(delta.x() != 0 ? delta.x() : delta.y(), 0);
        m_offset += delta;
        clampOffset();
        updateCursorOverlay();
        update();
    }
    e->accept();
}

void PaintCanvas::keyPressEvent(QKeyEvent *e)
{
    if (textKey(e)) { e->accept(); return; }
    switch (e->key()) {
    case Qt::Key_Space:
        if (!e->isAutoRepeat()) { m_spaceHeld = true; updateCursor(); updateCursorOverlay(); }
        e->accept();
        return;
    case Qt::Key_Escape:
        cancelPending();
        if (m_hasSel) { commitSelection(); m_selRect = QRect(); setHasSelection(false); update(); }
        e->accept();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_obj.active) commitShape(); else commitSelection();
        e->accept();
        return;
    case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_Up: case Qt::Key_Down:
        if (m_obj.active && m_obj.editing) {                         // setas movem a forma (Shift = 10 px)
            const int step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
            nudgeShape(e->key() == Qt::Key_Left ? -step : e->key() == Qt::Key_Right ? step : 0,
                       e->key() == Qt::Key_Up ? -step : e->key() == Qt::Key_Down ? step : 0);
            e->accept();
            return;
        }
        break;
    default:
        break;
    }
    QWidget::keyPressEvent(e);
}

void PaintCanvas::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_spaceHeld = false;
        updateCursor();
        e->accept();
        return;
    }
    QWidget::keyReleaseEvent(e);
}

void PaintCanvas::focusOutEvent(QFocusEvent *e)
{
    m_spaceHeld = false;
    updateCursor();
    QWidget::focusOutEvent(e);
}

void PaintCanvas::leaveEvent(QEvent *e)
{
    m_hasHover = false;
    updateCursorOverlay();
    emit cursorLeft();
    QWidget::leaveEvent(e);
}

// ------------------------------------------------- lógica de entrada comum

void PaintCanvas::pressAt(const QPointF &wp, Qt::MouseButton button, Qt::KeyboardModifiers mods, qreal pressure)
{
    m_mods = mods;
    if (button == Qt::MiddleButton || (button == Qt::LeftButton && m_spaceHeld)) {
        m_panning = true;
        m_panButton = button;
        m_panLast = wp;
        updateCursor();
        updateCursorOverlay();
        return;
    }
    if (button != Qt::LeftButton && button != Qt::RightButton) return;
    if (m_mouseDown || m_fp.active) return;      // durante a pré-visualização de um filtro não se desenha

    const QPointF ip = toImage(wp);
    m_hover = ip;
    m_hasHover = true;

    m_activeButton = button;
    m_mouseDown = true;
    m_pressure = pressure;
    m_strokeColor = (button == Qt::LeftButton) ? m_primary : m_secondary;
    m_fillColor = (button == Qt::LeftButton) ? m_secondary : m_primary;

    if (isFreehand(m_tool)) {
        commitSelection();
        beginStroke();
        m_lastPos = ip;
        strokeTo(ip, true);
        if (m_tool == Tool::Airbrush) m_airTimer.start();
    } else if (isShapeTool(m_tool)) {
        shapePress(wp, ip);
    } else {
        switch (m_tool) {
        case Tool::Bucket:
            commitSelection();
            bucketFill(floorPoint(ip), m_strokeColor);
            m_mouseDown = false;
            break;
        case Tool::Eyedropper:
            commitSelection();
            pickColor(ip, button == Qt::LeftButton);
            break;
        case Tool::Magnifier:                       // clique aproxima/afasta; arrastar (esquerdo) enquadra o retângulo
            m_magStart = m_magEnd = wp;
            m_magDrag = (button == Qt::LeftButton);
            if (!m_magDrag) { zoomAt(m_zoom / 2.0, wp); m_mouseDown = false; }
            break;
        case Tool::SelectRect: case Tool::SelectFree:
            selectionPress(wp, ip);
            break;
        default:
            m_mouseDown = false;
            break;
        }
    }
}

void PaintCanvas::moveAt(const QPointF &wp, Qt::KeyboardModifiers mods, qreal pressure)
{
    m_mods = mods;
    if (m_panning) {
        m_offset += wp - m_panLast;
        m_panLast = wp;
        clampOffset();
        update();
        return;
    }
    const QPointF ip = toImage(wp);
    m_hover = ip;
    m_hasHover = true;
    const QPoint pix = floorPoint(ip);
    if (m_image.rect().contains(pix)) emit cursorPositionChanged(pix); else emit cursorLeft();
    updateCursorOverlay();

    if (!m_mouseDown) {
        if (isShapeTool(m_tool)) {
            shapeHover(wp, ip);
        } else if (isSelectTool(m_tool) && !m_spaceHeld) {
            selectionHover(wp, pix);
        }
        return;
    }

    m_pressure = pressure;
    if (isFreehand(m_tool)) {
        strokeTo(ip, false);
    } else if (isShapeTool(m_tool)) {
        shapeDrag(wp, ip);
    } else {
        switch (m_tool) {
        case Tool::Eyedropper: pickColor(ip, m_activeButton == Qt::LeftButton); break;
        case Tool::SelectRect: case Tool::SelectFree: selectionMove(pix); break;
        case Tool::Magnifier: if (m_magDrag) { m_magEnd = wp; update(); } break;
        default: break;
        }
    }
}

void PaintCanvas::releaseAt(const QPointF &wp, Qt::MouseButton button, Qt::KeyboardModifiers mods)
{
    m_mods = mods;
    if (m_panning && button == m_panButton) {
        m_panning = false;
        updateCursor();
        return;
    }
    if (!m_mouseDown || button != m_activeButton) return;
    m_mouseDown = false;

    if (isFreehand(m_tool)) {
        endStroke(true);
    } else if (isShapeTool(m_tool)) {
        shapeRelease(wp);
    } else if (m_tool == Tool::Magnifier && m_magDrag) {
        m_magDrag = false;
        const QRectF r = QRectF(m_magStart, wp).normalized();
        if (r.width() < 6 || r.height() < 6) {
            zoomAt(m_zoom * 2.0, m_magStart);
        } else {                                          // enquadra o retângulo na janela
            const qreal z = qBound(0.05, qMin(width() / r.width(), height() / r.height()) * m_zoom, 64.0);
            const QPointF ic = toImage(r.center());
            setZoom(z);
            m_offset += QPointF(width() / 2.0, height() / 2.0) - toWidget(ic);
            clampOffset();
            update();
        }
    } else if (isSelectTool(m_tool)) {
        selectionRelease();
    }
}

