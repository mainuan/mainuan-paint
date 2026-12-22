#include "Icons.h"

#include <QPainter>
#include <functional>
#include <QPainterPath>
#include <QPixmap>
#include <QtMath>

namespace Icons {
namespace {

using Tool = PaintCanvas::Tool;

// paleta do Windows 7
const QColor kInk(0x2b, 0x3f, 0x5c);        // contorno azul-escuro
const QColor kBlue(0x3d, 0x7c, 0xd0);
const QColor kLightBlue(0xa9, 0xcb, 0xf2);
const QColor kRed(0xd8, 0x3b, 0x2f);
const QColor kYellow(0xf2, 0xc2, 0x33);
const QColor kGreen(0x4c, 0xa8, 0x3f);
const QColor kWood(0xd9, 0xa5, 0x5f);
const QColor kPink(0xf0, 0x8f, 0xa6);
const QColor kGray(0x8a, 0x93, 0xa0);
const QColor kPaper(0xff, 0xff, 0xff);

struct Canvas {
    QPixmap pm;
    QPainter p;
    explicit Canvas(int size)
        : pm(size * 2, size * 2)
    {
        pm.setDevicePixelRatio(2);
        pm.fill(Qt::transparent);
        p.begin(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.scale(size / 32.0, size / 32.0);          // desenhamos numa grade de 32 × 32
        p.setPen(QPen(kInk, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    }
    QIcon icon() { p.end(); return QIcon(pm); }
};

QPolygonF poly(std::initializer_list<QPointF> l) { return QPolygonF(QList<QPointF>(l)); }

void rotated(QPainter &p, const QPointF &c, qreal deg, const std::function<void()> &draw)
{
    p.save();
    p.translate(c);
    p.rotate(deg);
    draw();
    p.restore();
}

// forma de uma ferramenta de forma, centrada numa caixa
void shapeOutline(QPainter &p, Tool t, const QRectF &r, const QColor &line, const QColor &fillc, qreal lw)
{
    p.setPen(QPen(line, lw, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(fillc);
    const QPointF c = r.center();
    const qreal R = qMin(r.width(), r.height()) / 2;
    switch (t) {
    case Tool::Line: p.drawLine(r.bottomLeft(), r.topRight()); break;
    case Tool::Curve: {
        QPainterPath q; q.moveTo(r.bottomLeft()); q.cubicTo(QPointF(r.left() + r.width() * 0.2, r.top() - r.height() * 0.2), QPointF(r.right() - r.width() * 0.5, r.bottom() + r.height() * 0.4), r.topRight());
        p.setBrush(Qt::NoBrush); p.drawPath(q); break; }
    case Tool::Rectangle: p.drawRect(r); break;
    case Tool::RoundedRect: p.drawRoundedRect(r, r.width() * 0.22, r.width() * 0.22); break;
    case Tool::Ellipse: p.drawEllipse(r); break;
    case Tool::Triangle: p.drawPolygon(poly({{c.x(), r.top()}, r.bottomRight(), r.bottomLeft()})); break;
    case Tool::RightTriangle: p.drawPolygon(poly({r.topLeft(), r.bottomRight(), r.bottomLeft()})); break;
    case Tool::Diamond: p.drawPolygon(poly({{c.x(), r.top()}, {r.right(), c.y()}, {c.x(), r.bottom()}, {r.left(), c.y()}})); break;
    case Tool::Pentagon: case Tool::RegularPolygon: {
        const int n = (t == Tool::Pentagon) ? 5 : 6;
        QPolygonF pg;
        for (int i = 0; i < n; ++i) { const qreal a = -M_PI / 2 + i * 2 * M_PI / n + (n == 6 ? M_PI / 6 : 0); pg << QPointF(c.x() + R * std::cos(a), c.y() + R * std::sin(a)); }
        p.drawPolygon(pg); break; }
    case Tool::Star: {
        QPolygonF pg;
        for (int i = 0; i < 10; ++i) { const qreal a = -M_PI / 2 + i * M_PI / 5, rr = (i % 2) ? R * 0.42 : R; pg << QPointF(c.x() + rr * std::cos(a), c.y() + rr * std::sin(a)); }
        p.drawPolygon(pg); break; }
    case Tool::Arrow:
        p.drawPolygon(poly({{r.left(), c.y() - R * 0.28}, {c.x() + R * 0.1, c.y() - R * 0.28}, {c.x() + R * 0.1, r.top()}, {r.right(), c.y()},
                            {c.x() + R * 0.1, r.bottom()}, {c.x() + R * 0.1, c.y() + R * 0.28}, {r.left(), c.y() + R * 0.28}}));
        break;
    case Tool::Polygon:
        p.drawPolygon(poly({{r.left() + R * 0.1, r.bottom()}, {r.left(), c.y() - R * 0.2}, {c.x() - R * 0.2, r.top()}, {r.right(), c.y() - R * 0.4}, {r.right() - R * 0.2, r.bottom() - R * 0.1}}));
        break;
    default: break;
    }
}

bool isShape(Tool t)
{
    switch (t) {
    case Tool::Line: case Tool::Curve: case Tool::Rectangle: case Tool::RoundedRect: case Tool::Ellipse:
    case Tool::Triangle: case Tool::RightTriangle: case Tool::Diamond: case Tool::Pentagon:
    case Tool::RegularPolygon: case Tool::Star: case Tool::Arrow: case Tool::Polygon: return true;
    default: return false;
    }
}

} // namespace

QIcon tool(Tool t, int size)
{
    Canvas c(size);
    QPainter &p = c.p;
    if (isShape(t)) {
        shapeOutline(p, t, QRectF(5, 5, 22, 22), kBlue.darker(130), kLightBlue, 2.0);
        return c.icon();
    }
    switch (t) {
    case Tool::SelectRect:
        p.setPen(QPen(kInk, 1.6, Qt::DashLine)); p.setBrush(QColor(169, 203, 242, 90)); p.drawRect(QRectF(5, 7, 22, 18));
        break;
    case Tool::SelectFree: {
        p.setPen(QPen(kInk, 1.6, Qt::DashLine)); p.setBrush(QColor(169, 203, 242, 90));
        QPainterPath q; q.moveTo(6, 20); q.cubicTo(3, 8, 16, 3, 22, 8); q.cubicTo(30, 12, 22, 17, 25, 24); q.cubicTo(18, 27, 12, 22, 6, 20);
        p.drawPath(q); break; }
    case Tool::Magnifier:
        p.setPen(QPen(kInk, 2.0)); p.setBrush(QColor(210, 232, 255, 200)); p.drawEllipse(QPointF(13, 13), 8, 8);
        p.setPen(QPen(kWood.darker(150), 4.5, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(19.5, 19.5), QPointF(27, 27));
        p.setPen(QPen(Qt::white, 1.6)); p.drawArc(QRectF(8, 8, 8, 8), 100 * 16, 80 * 16);
        break;
    case Tool::Pencil:
        rotated(p, QPointF(16, 16), 45, [&] {
            p.setBrush(kYellow); p.drawRect(QRectF(-12, -3, 17, 6));
            p.setBrush(kPink); p.drawRect(QRectF(-15, -3, 3, 6));
            p.setBrush(kWood); p.drawPolygon(poly({{5, -3}, {12, 0}, {5, 3}}));
            p.setBrush(kInk); p.drawPolygon(poly({{9.5, -1.2}, {12, 0}, {9.5, 1.2}}));
        });
        break;
    case Tool::Brush:
        rotated(p, QPointF(16, 16), 45, [&] {
            p.setBrush(kWood); p.drawRoundedRect(QRectF(-5, -2, 17, 4), 2, 2);                 // cabo
            p.setBrush(kGray); p.drawRect(QRectF(-8, -3, 4, 6));                             // virola
            p.setBrush(kBlue); p.drawPolygon(poly({{-8, -3}, {-14, -1}, {-15, 1.5}, {-12, 3.5}, {-8, 3}}));
        });
        break;
    case Tool::Marker:
        rotated(p, QPointF(16, 16), 45, [&] {
            p.setBrush(kYellow); p.drawRoundedRect(QRectF(-12, -4, 17, 8), 2, 2);
            p.setBrush(kInk); p.drawPolygon(poly({{5, -3}, {12, -1.2}, {12, 1.2}, {5, 3}}));
            p.setBrush(QColor(255, 244, 120)); p.drawRect(QRectF(-8, -4, 5, 8));
        });
        break;
    case Tool::Calligraphy:
        rotated(p, QPointF(16, 16), 45, [&] {
            p.setBrush(kInk); p.drawRoundedRect(QRectF(-4, -2.6, 16, 5.2), 2, 2);
            p.setBrush(kGray); p.drawPolygon(poly({{-4, -2.6}, {-11, -4}, {-11, 4}, {-4, 2.6}}));
            p.setPen(QPen(kInk, 1.6)); p.drawLine(QPointF(-11, -4), QPointF(-11, 4));
        });
        break;
    case Tool::Airbrush:
        p.setBrush(kGray); p.drawRoundedRect(QRectF(5, 14, 14, 7), 2, 2); p.drawRect(QRectF(15, 9, 5, 6));
        p.setPen(Qt::NoPen); p.setBrush(kBlue);
        for (const QPointF &d : {QPointF(23, 12), QPointF(26, 9), QPointF(26, 15), QPointF(24.5, 18), QPointF(28, 12), QPointF(22, 7), QPointF(29, 18)}) p.drawEllipse(d, 1.2, 1.2);
        break;
    case Tool::Oil:
        rotated(p, QPointF(16, 16), 45, [&] {
            p.setBrush(kWood.darker(120)); p.drawRoundedRect(QRectF(-3, -1.8, 15, 3.6), 1.8, 1.8);
            p.setBrush(kGray); p.drawRect(QRectF(-8, -3, 5, 6));
            p.setBrush(kRed); p.drawPolygon(poly({{-8, -3}, {-13, -4}, {-16, 0}, {-13, 4}, {-8, 3}}));
        });
        break;
    case Tool::Crayon:
        rotated(p, QPointF(16, 16), 45, [&] {
            p.setBrush(kGreen); p.drawRoundedRect(QRectF(-12, -4, 17, 8), 1.5, 1.5);
            p.setBrush(QColor(255, 255, 255, 160)); p.drawRect(QRectF(-8, -4, 3, 8)); p.drawRect(QRectF(-1, -4, 3, 8));
            p.setBrush(kGreen.darker(130)); p.drawPolygon(poly({{5, -4}, {12, 0}, {5, 4}}));
        });
        break;
    case Tool::Graphite:
        rotated(p, QPointF(16, 16), 45, [&] {
            p.setBrush(kGray); p.drawRect(QRectF(-12, -3, 17, 6));
            p.setBrush(kPaper); p.drawRect(QRectF(-12, -3, 3, 6));
            p.setBrush(kWood); p.drawPolygon(poly({{5, -3}, {12, 0}, {5, 3}}));
            p.setBrush(kInk); p.drawPolygon(poly({{9.5, -1.2}, {12, 0}, {9.5, 1.2}}));
        });
        break;
    case Tool::Charcoal:
        rotated(p, QPointF(16, 16), 45, [&] { p.setBrush(QColor(0x3a, 0x3a, 0x3a)); p.drawRoundedRect(QRectF(-11, -3.5, 20, 7), 2, 2); });
        p.setPen(Qt::NoPen); p.setBrush(QColor(0x55, 0x55, 0x55));
        for (const QPointF &d : {QPointF(6, 26), QPointF(10, 28), QPointF(4, 22), QPointF(13, 25)}) p.drawEllipse(d, 1.1, 1.1);
        break;
    case Tool::Watercolor: {
        QPainterPath d; d.moveTo(16, 4); d.cubicTo(16, 4, 7, 14, 7, 20); d.cubicTo(7, 25, 11, 28, 16, 28); d.cubicTo(21, 28, 25, 25, 25, 20); d.cubicTo(25, 14, 16, 4, 16, 4);
        p.setBrush(QColor(0x52, 0xa6, 0xe8)); p.drawPath(d);
        p.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap)); p.drawArc(QRectF(10.5, 17, 9, 8), 200 * 16, 80 * 16);
        break; }
    case Tool::Eraser:
        rotated(p, QPointF(16, 17), -35, [&] {
            p.setBrush(kPink); p.drawRoundedRect(QRectF(-4, -6, 14, 12), 2, 2);
            p.setBrush(kLightBlue); p.drawRoundedRect(QRectF(-12, -6, 9, 12), 2, 2);
        });
        break;
    case Tool::Bucket: {
        p.setBrush(kLightBlue);
        QPainterPath b; b.moveTo(6, 15); b.lineTo(14, 7); b.lineTo(23, 16); b.lineTo(15, 24); b.closeSubpath();
        p.drawPath(b);
        p.setPen(QPen(kInk, 1.5)); p.drawArc(QRectF(10, 2.5, 8, 9), 40 * 16, 190 * 16);
        p.setPen(Qt::NoPen); p.setBrush(kRed);
        QPainterPath d; d.moveTo(26, 18); d.cubicTo(26, 21, 24, 22, 24, 24); d.cubicTo(24, 26.5, 28, 26.5, 28, 24); d.cubicTo(28, 22, 26, 21, 26, 18);
        p.drawPath(d);
        break; }
    case Tool::Eyedropper:
        rotated(p, QPointF(16, 16), 45, [&] {
            p.setBrush(kBlue); p.drawRoundedRect(QRectF(-4, -4.5, 12, 9), 4, 4);                // bulbo
            p.setBrush(kGray); p.drawRect(QRectF(-9, -2.2, 6, 4.4));                           // haste
            p.setBrush(kInk); p.drawPolygon(poly({{-9, -1.4}, {-13, 0}, {-9, 1.4}}));
        });
        break;
    case Tool::Text:
        p.setPen(Qt::NoPen); p.setBrush(kInk);
        { QFont f(QStringLiteral("serif")); f.setBold(true); f.setPixelSize(26); p.setFont(f); p.setPen(kInk);
          p.drawText(QRectF(2, 1, 28, 30), Qt::AlignCenter, QStringLiteral("A")); }
        break;
    default: break;
    }
    return c.icon();
}

QIcon action(Action a, int size)
{
    Canvas c(size);
    QPainter &p = c.p;
    auto sheet = [&](const QRectF &r, const QColor &fill = kPaper) {
        p.setBrush(fill); p.drawRect(r);
        p.setPen(QPen(kGray, 1.0)); for (qreal y = r.top() + 4; y < r.bottom() - 2; y += 3.2) p.drawLine(QPointF(r.left() + 2, y), QPointF(r.right() - 2, y));
        p.setPen(QPen(kInk, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    };
    switch (a) {
    case Action::App:
        p.setPen(Qt::NoPen); p.setBrush(kBlue); p.drawRoundedRect(QRectF(3, 3, 26, 26), 5, 5);
        p.setBrush(kYellow); p.drawEllipse(QPointF(11, 21), 4, 4); p.setBrush(kRed); p.drawEllipse(QPointF(20, 12), 4, 4); p.setBrush(kGreen); p.drawEllipse(QPointF(21, 22), 3, 3);
        break;
    case Action::Paste:
        p.setBrush(kWood); p.drawRoundedRect(QRectF(4, 6, 18, 22), 2, 2);
        p.setBrush(kGray); p.drawRoundedRect(QRectF(9, 3, 8, 6), 2, 2);
        sheet(QRectF(12, 13, 16, 16));
        break;
    case Action::Cut:
        p.setPen(QPen(kInk, 1.8)); p.drawLine(QPointF(9, 4), QPointF(21, 20)); p.drawLine(QPointF(23, 4), QPointF(11, 20));
        p.setBrush(kBlue); p.drawEllipse(QPointF(10, 24), 4.2, 4.2); p.drawEllipse(QPointF(22, 24), 4.2, 4.2);
        break;
    case Action::Copy:
        sheet(QRectF(5, 4, 15, 19), kLightBlue); sheet(QRectF(13, 10, 15, 19));
        break;
    case Action::Crop:
        p.setPen(QPen(kInk, 2.4, Qt::SolidLine, Qt::SquareCap)); p.drawLine(QPointF(9, 3), QPointF(9, 23)); p.drawLine(QPointF(9, 23), QPointF(29, 23));
        p.drawLine(QPointF(3, 9), QPointF(23, 9)); p.drawLine(QPointF(23, 9), QPointF(23, 29));
        break;
    case Action::Resize:
        p.setBrush(kLightBlue); p.drawRect(QRectF(4, 12, 14, 16)); p.setBrush(QColor(255, 255, 255, 120)); p.drawRect(QRectF(10, 5, 18, 18));
        p.setPen(QPen(kRed, 1.8)); p.drawLine(QPointF(22, 10), QPointF(27, 5)); p.drawLine(QPointF(23, 5), QPointF(27, 5)); p.drawLine(QPointF(27, 5), QPointF(27, 9));
        break;
    case Action::Rotate:
        p.setBrush(kLightBlue); p.drawRect(QRectF(8, 12, 16, 14));
        p.setPen(QPen(kRed, 2.0, Qt::SolidLine, Qt::RoundCap)); p.setBrush(Qt::NoBrush); p.drawArc(QRectF(4, 2, 24, 18), 30 * 16, 130 * 16);
        p.setBrush(kRed); p.setPen(Qt::NoPen); p.drawPolygon(poly({{25.5, 4.5}, {28.5, 11}, {21, 9.5}}));
        break;
    case Action::Select:
        p.setPen(QPen(kInk, 1.6, Qt::DashLine)); p.setBrush(QColor(169, 203, 242, 90)); p.drawRect(QRectF(4, 6, 20, 17));
        p.setPen(QPen(kInk, 1.2)); p.setBrush(Qt::white); p.drawPolygon(poly({{18, 14}, {18, 28}, {22, 24.5}, {25, 30}, {27.5, 28.8}, {24.6, 23.4}, {29.5, 23}}));
        break;
    case Action::Undo: case Action::Redo: {
        if (a == Action::Redo) { p.translate(32, 0); p.scale(-1, 1); }
        p.setPen(QPen(kBlue.darker(120), 3.2, Qt::SolidLine, Qt::RoundCap)); p.setBrush(Qt::NoBrush);
        QPainterPath q; q.moveTo(8, 14); q.cubicTo(14, 6, 26, 9, 26, 19); p.drawPath(q);
        p.setPen(Qt::NoPen); p.setBrush(kBlue.darker(120)); p.drawPolygon(poly({{3, 15}, {12, 9}, {12, 21}}));
        break; }
    case Action::Save:
        p.setBrush(kBlue); p.drawRoundedRect(QRectF(4, 4, 24, 24), 2.5, 2.5);
        p.setBrush(kPaper); p.drawRect(QRectF(9, 4, 14, 9)); p.setBrush(kGray); p.drawRect(QRectF(8, 18, 16, 10));
        p.setBrush(kInk); p.drawRect(QRectF(18, 6, 3, 5));
        break;
    case Action::New: sheet(QRectF(7, 4, 18, 24)); p.setPen(Qt::NoPen); p.setBrush(kYellow); p.drawEllipse(QPointF(23, 8), 5, 5); break;
    case Action::Open:
        p.setBrush(kYellow.darker(110)); p.drawPolygon(poly({{3, 8}, {12, 8}, {14, 11}, {27, 11}, {27, 26}, {3, 26}}));
        p.setBrush(kYellow); p.drawPolygon(poly({{3, 26}, {8, 14}, {30, 14}, {26, 26}}));
        break;
    case Action::ZoomIn: case Action::ZoomOut: {
        p.setPen(QPen(kInk, 2.0)); p.setBrush(QColor(210, 232, 255, 200)); p.drawEllipse(QPointF(13, 13), 8.5, 8.5);
        p.setPen(QPen(kWood.darker(150), 4.5, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(20, 20), QPointF(28, 28));
        p.setPen(QPen(kRed, 2.4, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(9, 13), QPointF(17, 13));
        if (a == Action::ZoomIn) p.drawLine(QPointF(13, 9), QPointF(13, 17));
        break; }
    case Action::ZoomActual:
        p.setPen(QPen(kInk, 2.0)); p.setBrush(QColor(210, 232, 255, 200)); p.drawEllipse(QPointF(13, 13), 8.5, 8.5);
        p.setPen(QPen(kWood.darker(150), 4.5, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(20, 20), QPointF(28, 28));
        { QFont f; f.setBold(true); f.setPixelSize(10); p.setFont(f); p.setPen(kInk); p.drawText(QRectF(4, 4, 18, 18), Qt::AlignCenter, QStringLiteral("1:1")); }
        break;
    case Action::ZoomFit:
        p.setBrush(kLightBlue); p.drawRect(QRectF(7, 8, 18, 16));
        p.setPen(QPen(kRed, 1.8, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(3, 3), QPointF(8, 3)); p.drawLine(QPointF(3, 3), QPointF(3, 8)); p.drawLine(QPointF(29, 29), QPointF(24, 29)); p.drawLine(QPointF(29, 29), QPointF(29, 24));
        p.drawLine(QPointF(29, 3), QPointF(24, 3)); p.drawLine(QPointF(29, 3), QPointF(29, 8)); p.drawLine(QPointF(3, 29), QPointF(8, 29)); p.drawLine(QPointF(3, 29), QPointF(3, 24));
        break;
    case Action::Grid:
        p.setBrush(kPaper); p.drawRect(QRectF(4, 4, 24, 24)); p.setPen(QPen(kBlue, 1.2));
        for (int i = 1; i < 4; ++i) { p.drawLine(QPointF(4 + i * 6, 4), QPointF(4 + i * 6, 28)); p.drawLine(QPointF(4, 4 + i * 6), QPointF(28, 4 + i * 6)); }
        break;
    case Action::FullScreen:
        p.setBrush(kLightBlue); p.drawRect(QRectF(6, 7, 20, 18)); p.setPen(QPen(kInk, 2.0, Qt::SolidLine, Qt::SquareCap));
        for (int sx : {0, 1}) for (int sy : {0, 1}) { const qreal x = sx ? 29 : 3, y = sy ? 29 : 3; p.drawLine(QPointF(x, y), QPointF(x + (sx ? -5 : 5), y)); p.drawLine(QPointF(x, y), QPointF(x, y + (sy ? -5 : 5))); }
        break;
    case Action::StatusBar:
        p.setBrush(kPaper); p.drawRect(QRectF(4, 5, 24, 22)); p.setBrush(kLightBlue); p.drawRect(QRectF(4, 22, 24, 5));
        break;
    case Action::EditColors:
        p.setPen(QPen(kInk, 1.2));
        for (int i = 0; i < 6; ++i) { p.setBrush(QColor::fromHsv(i * 60, 200, 230)); p.drawPie(QRectF(4, 4, 24, 24), (i * 60) * 16, 60 * 16); }
        p.setBrush(kPaper); p.drawEllipse(QPointF(16, 16), 5, 5);
        break;
    case Action::Outline:
        p.setPen(QPen(kBlue.darker(130), 3.0)); p.setBrush(Qt::NoBrush); p.drawRoundedRect(QRectF(5, 7, 22, 18), 3, 3);
        break;
    case Action::Fill:
        p.setPen(Qt::NoPen); p.setBrush(kBlue); p.drawRoundedRect(QRectF(5, 7, 22, 18), 3, 3);
        break;
    case Action::Size:
        p.setPen(QPen(kInk, 1.2)); for (int i = 0; i < 4; ++i) { p.setPen(QPen(kInk, 1 + i * 1.4, Qt::SolidLine, Qt::FlatCap)); p.drawLine(QPointF(4, 6 + i * 7), QPointF(28, 6 + i * 7)); }
        break;
    case Action::Brushes: return tool(Tool::Brush, size);
    case Action::Shapes: return tool(Tool::Star, size);
    case Action::FilterColor:
        p.setPen(QPen(kInk, 1.2));
        for (int i = 0; i < 3; ++i) { const QColor cc[] = {QColor(230, 60, 60, 190), QColor(60, 190, 80, 190), QColor(60, 100, 230, 190)}; p.setBrush(cc[i]); p.drawEllipse(QPointF(12 + i * 6 - (i == 1 ? 3 : 0), 12 + (i == 1 ? 8 : 0)), 8, 8); }
        break;
    case Action::FilterBlur:
        p.setPen(Qt::NoPen); for (int i = 0; i < 4; ++i) { p.setBrush(QColor(60, 120, 220, 220 - i * 50)); p.drawEllipse(QPointF(16, 16), 5 + i * 3.2, 5 + i * 3.2); }
        break;
    case Action::FilterEffect:
        p.setBrush(kYellow); p.setPen(QPen(kInk, 1.2));
        { QPolygonF s; for (int i = 0; i < 8; ++i) { const qreal ang = -M_PI / 2 + i * M_PI / 4, r = (i % 2) ? 5 : 13; s << QPointF(16 + r * std::cos(ang), 16 + r * std::sin(ang)); } p.drawPolygon(s); }
        break;
    case Action::FilterShadow:
        p.setPen(Qt::NoPen); p.setBrush(QColor(0, 0, 0, 90)); p.drawRoundedRect(QRectF(10, 10, 18, 18), 3, 3);
        p.setPen(QPen(kInk, 1.4)); p.setBrush(kBlue); p.drawRoundedRect(QRectF(4, 4, 18, 18), 3, 3);
        break;
    }
    return c.icon();
}

QIcon filter(PaintCanvas::Filter f, int size)
{
    using F = PaintCanvas::Filter;
    switch (f) {
    case F::GaussianBlur: case F::BoxBlur: case F::MotionBlur: case F::Sharpen: case F::Denoise: return action(Action::FilterBlur, size);
    case F::DropShadow: case F::Glow: return action(Action::FilterShadow, size);
    case F::BrightnessContrast: case F::HueSaturation: case F::ColorBalance: case F::Levels:
    case F::Sepia: case F::Posterize: case F::Threshold: return action(Action::FilterColor, size);
    default: return action(Action::FilterEffect, size);
    }
}

QIcon sizeLine(int thickness, int w, int h)
{
    QPixmap pm(w * 2, h * 2);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(kInk, qMin<qreal>(thickness, h - 2), Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(4, h / 2.0), QPointF(w - 4, h / 2.0));
    return QIcon(pm);
}

QIcon colorSwatch(const QColor &col, int size)
{
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r(2, 2, size - 4, size - 4);
    if (col.alpha() < 255) {                                            // xadrez para cores translúcidas
        p.setPen(Qt::NoPen); p.setBrush(Qt::white); p.drawRect(r); p.setBrush(QColor(200, 200, 200));
        const int s = 4; for (int y = 0; y < int(r.height()); y += s) for (int x = 0; x < int(r.width()); x += s) if (((x + y) / s) % 2) p.drawRect(QRectF(r.left() + x, r.top() + y, s, s));
    }
    p.setPen(QPen(QColor(90, 100, 115), 1.2)); p.setBrush(col); p.drawRect(r);
    return QIcon(pm);
}

} // namespace Icons
