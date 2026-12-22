#pragma once

#include <QColor>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointF>
#include <QRect>
#include <QTextLayout>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <functional>

// Widget de pintura de camada única (Qt 6).
// Fundo transparente, desfazer/refazer, zoom/pan, seleção, formas, balde etc.
class PaintCanvas : public QWidget
{
    Q_OBJECT

public:
    enum class Tool {
        Pencil, Brush, Marker, Calligraphy, Airbrush, Eraser,
        Oil, Crayon, Graphite, Charcoal, Watercolor,
        Bucket, Eyedropper, Text,
        Line, Curve, Rectangle, RoundedRect, Ellipse, Triangle, RightTriangle,
        Diamond, Pentagon, RegularPolygon, Star, Arrow, Polygon,
        SelectRect, SelectFree, Magnifier
    };
    enum class ShapeFill { Outline, OutlineAndFill, FillOnly };

    // ---- filtros de imagem (menu "além do Paint")
    enum class Filter {
        BrightnessContrast, HueSaturation, ColorBalance, Levels, Sepia, Posterize, Threshold,
        GaussianBlur, BoxBlur, MotionBlur, Sharpen, Denoise,
        Pixelate, Noise, Vignette, Emboss, EdgeDetect, Sketch, DropShadow, Glow
    };
    struct FilterParam { QString label; qreal min, max, def; bool integer; };
    struct FilterInfo { QString name; QVector<FilterParam> params; bool usesColor; };
    struct FilterParams { QVector<qreal> values; QColor color = Qt::black; };
    static FilterInfo filterInfo(Filter f);                         // nome e controles do filtro (para montar interfaces)
    static FilterParams defaultFilterParams(Filter f);
    // Aplica o filtro a um QImage qualquer (premultiplicado ou não); devolve ARGB32 premultiplicado.
    static QImage applyFilterToImage(Filter f, const QImage &img, const FilterParams &params);
    // Ponta do pincel: redonda (oval se a proporção < 1) ou quadrada (retângulo se a proporção < 1).
    enum class TipShape { Round, Square };

    explicit PaintCanvas(QWidget *parent = nullptr);

    // ---- configuração das ferramentas
    Tool tool() const { return m_tool; }
    QColor primaryColor() const { return m_primary; }
    QColor secondaryColor() const { return m_secondary; }
    int brushSize() const { return m_brushSize; }
    qreal zoom() const { return m_zoom; }
    TipShape tipShape() const { return m_tipShape; }
    qreal tipAspect() const { return m_tipAspect; }          // espessura / largura, 0.05..1
    qreal tipAngle() const { return m_tipAngle; }            // graus
    bool tipFollowsStroke() const { return m_tipFollow; }

    // ---- documento
    QImage image() const;                       // inclui seleção flutuante
    void setImage(const QImage &img);
    void newImage(const QSize &size, const QColor &fill = Qt::transparent);
    bool loadFromFile(const QString &path, QString *error = nullptr);
    bool saveToFile(const QString &path, QString *error = nullptr);
    bool isModified() const { return m_modified; }
    void setModified(bool m);

    bool canUndo() const { return !m_undo.isEmpty() || m_obj.active; }
    bool canRedo() const { return !m_redo.isEmpty(); }
    bool hasSelection() const { return m_hasSel; }

    QSize sizeHint() const override { return QSize(900, 650); }

public slots:
    void setTool(PaintCanvas::Tool t);
    void setPrimaryColor(const QColor &c);
    void setSecondaryColor(const QColor &c);
    void swapColors();
    void setBrushSize(int s);
    void setOpacity(qreal o);          // 0..1
    void setHardness(qreal h);         // 0..1 (pincel macio)
    void setTipShape(PaintCanvas::TipShape s);
    void setTipAspect(qreal aspect);   // 0.05..1 (1 = redondo/quadrado; menor = oval/retângulo)
    void setTipAngle(qreal degrees);   // rotação da ponta
    void setTipFollowsStroke(bool on); // ponta "chata": largura perpendicular à direção do traço
    void setAntialiasing(bool on);
    void setShapeFill(PaintCanvas::ShapeFill f);
    void setLineStyle(Qt::PenStyle s);
    void setCornerRadius(int r);
    void setPolygonSides(int n);        // polígono regular: 3..64 lados
    void setShapeRotation(qreal deg);   // rotação das formas com quadro (0° = vértice/topo para cima); vale para a forma em edição
    void setStarPoints(int n);          // estrela: 3..64 pontas
    void commitShape();                 // rasteriza a forma em edição (Enter / clique fora)
    void cancelShape();                 // descarta a forma em edição (Esc / Delete)
    void setStarInnerRatio(qreal r);    // raio interno / raio externo (0.05..0.95)
    void setFillTolerance(int t);      // 0..255
    void setFillContiguous(bool on);
    void setTextFont(const QFont &f);  // use pixelSize; vale ao vivo para o texto em edição
    void setTextOpaque(bool on);       // fundo do texto: opaco (cor secundária) ou transparente
    void setPressureEnabled(bool on);
    void setGridVisible(bool on);
    void setGridSpacing(int px);               // espaçamento da grade em pixels da imagem (>= 1)
    void setGridColor(const QColor &c);
    void setGridMinZoom(qreal z);              // zoom a partir do qual a grade aparece (1.0 = 100%)
    int gridSpacing() const { return m_gridStep; }
    QColor gridColor() const { return m_gridColor; }
    qreal gridMinZoom() const { return m_gridMinZoom; }

    void undo();
    void redo();
    void clearImage();
    void cut();
    void copy();
    void paste();
    void insertImage(const QImage &img);   // insere como seleção flutuante (move/redimensiona até confirmar)
    void deleteSelection();
    void selectAll();
    void deselect();
    void cropToSelection();
    void setSelectionTransparent(bool on);       // seleção flutuante ignora a cor de fundo (secundária)
    bool selectionTransparent() const { return m_selTransparent; }
    void setWorkspaceColor(const QColor &c) { m_workspace = c; update(); }   // cor da área ao redor da imagem (padrão: derivada da paleta)
    void setSelectionFillsBackground(bool on) { m_selFillBg = on; }   // ao mover/recortar, o local de origem recebe a cor secundária (padrão: fica transparente)
    bool selectionFillsBackground() const { return m_selFillBg; }
    void rotateSelection(qreal degrees);         // gira livremente a seleção (suavizado)
    void scaleSelection(const QSize &size);      // redimensiona a seleção
    void skew(qreal horizontalDeg, qreal verticalDeg);   // inclina a seleção (ou a imagem toda, sem seleção)
    void rotate180();
    // Filtros: respeitam a seleção (retangular ou livre). applyFilter aplica direto; os demais dão
    // pré-visualização ao vivo (begin → update… → commit ou cancel). Um passo de undo por filtro.
    void applyFilter(Filter f, const FilterParams &params);
    void beginFilterPreview(Filter f, const FilterParams &params);
    void updateFilterPreview(const FilterParams &params);
    void commitFilterPreview();
    void cancelFilterPreview();
    bool filterPreviewActive() const { return m_fp.active; }
    QRect selectionBounds() const { return m_hasSel ? selectionRect() : QRect(); }

    void flipHorizontal();
    void flipVertical();
    void rotate90(bool clockwise);
    void invertColors();
    void grayscale();
    void resizeCanvas(const QSize &size);   // corta/expande (transparente)
    void scaleImage(const QSize &size);     // redimensiona o conteúdo

    void zoomIn();
    void zoomOut();
    void zoomActual();
    void zoomFit(bool onlyShrink = false);
    void setZoom(qreal z);

signals:
    void toolChanged(PaintCanvas::Tool t);
    void primaryColorChanged(const QColor &c);
    void secondaryColorChanged(const QColor &c);
    void zoomChanged(qreal z);
    void cursorPositionChanged(const QPoint &p);
    void cursorLeft();
    void historyChanged();
    void modifiedChanged(bool modified);
    void imageSizeChanged(const QSize &s);
    void selectionChanged(bool has);
    void shapeRotationChanged(int degrees);   // alça de rotação arrastada: sincroniza o controle da interface
    void shapeEditingChanged(bool editing);
    void filterPreviewChanged(bool active);   // há (ou deixou de haver) uma forma editável pendente

protected:
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void tabletEvent(QTabletEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    bool event(QEvent *e) override;
    void leaveEvent(QEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;

private:
    enum class SelDrag { None, Defining, Moving, Resizing };
    static bool isSelectTool(Tool t) { return t == Tool::SelectRect || t == Tool::SelectFree; }

    // ---- vista
    QPointF toImage(const QPointF &w) const { return (w - m_offset) / m_zoom; }
    QPointF toWidget(const QPointF &i) const { return m_offset + i * m_zoom; }
    QRect widgetRectFor(const QRect &imageRect) const;
    void clampOffset();
    void zoomAt(qreal z, const QPointF &anchor);
    void updateCursor();
    void updateCursorOverlay();
    QRect cursorOverlayRect() const;
    qreal brushDiameter() const;
    bool usesBrushCursor() const;
    bool usesTip() const;               // ferramentas que respeitam a ponta
    bool customTip() const { return m_tipShape == TipShape::Square || m_tipAspect < 0.999; }
    qreal tipAngleNow() const;
    void updateTipDirection(const QPointF &from, const QPointF &to);
    QPolygonF tipPolygon(const QPointF &center, qreal size, qreal angleDeg) const;
    void drawTipSweep(QPainter &p, const QPointF &a, const QPointF &b, qreal size, qreal angleDeg, bool dot) const;
    void shapedAlong(const QPointF &a, const QPointF &b, qreal size, qreal angleDeg);
    void shapedDab(const QPointF &c, qreal size, qreal angleDeg);

    // ---- entrada (mouse e tablet)
    void pressAt(const QPointF &wp, Qt::MouseButton b, Qt::KeyboardModifiers m, qreal pressure);
    void moveAt(const QPointF &wp, Qt::KeyboardModifiers m, qreal pressure);
    void releaseAt(const QPointF &wp, Qt::MouseButton b, Qt::KeyboardModifiers m);

    // ---- histórico / documento
    void pushUndo(const QImage &before);
    void trimUndo();
    void afterHistoryChange();
    void applyImageChange(const QImage &img);
    void filterRegion(const std::function<void(QImage &)> &fn);
    void imageReplaced();
    void resetInteractionState();
    void ensureLayer();

    // ---- traço (camada temporária + composição com opacidade)
    void beginStroke();
    void endStroke(bool commit);
    void compositeRegion(const QRect &r);
    void strokeTo(const QPointF &to, bool first);
    QRect sprayAt(const QPointF &c, qreal radius);
    // pincéis artísticos
    void initOil();
    void oilSegment(const QPointF &a, const QPointF &b, qreal pressure, bool dot, qreal angleDeg);
    void textureDab(const QPointF &c, qreal radius, qreal pressure, qreal angleDeg);
    void textureAlong(const QPointF &a, const QPointF &b, qreal radius, qreal pressure, qreal angleDeg);

    // ---- formas editáveis (objeto vetorial pendente até ser rasterizado)
    struct ShapeObj {
        bool active = false;          // há uma forma pendente (em criação ou em edição)
        bool editing = false;         // criação concluída: pode mover/redimensionar/girar
        Tool kind = Tool::Rectangle;
        // formas com quadro: centro, semi-largura/altura e rotação (graus)
        QPointF center;
        qreal hw = 0, hh = 0, rot = 0;
        // formas por pontos: linha, seta, curva (p0, c1, c2, p3) e polígono livre
        QVector<QPointF> pts;
        // estilo (alterável ao vivo)
        QColor outline, fill;
        bool swapped = false;         // criada com o botão direito: contorno = cor secundária, preenchimento = primária
        int width = 1;
        Qt::PenStyle style = Qt::SolidLine;
        ShapeFill fillMode = ShapeFill::Outline;
        int corner = 24, sides = 6, starPts = 5;
        qreal inner = 0.382, opacity = 1.0;
        bool aa = true;
        // criação
        QPointF anchor;
        int curveStage = 0;
        bool polyOpen = false;
        QPointF hover;
        bool hasHover = false;
        // texto
        QString text;
        QFont font;
        int caret = 0;
        bool textOpaque = false;
    };
    enum class ShapeOp { None, Creating, Moving, Resizing, Rotating, MovingPoint };
    enum class ShapeHitKind { None, Body, Rotate, Resize, Point };
    struct ShapeHit { ShapeHitKind kind = ShapeHitKind::None; int index = 0; };

    static bool isFrameShape(Tool t);
    static bool isShapeTool(Tool t);
    QRectF shapeRect(const QPointF &a, const QPointF &b) const;
    QTransform frameXform(const ShapeObj &o) const;
    QPainterPath shapePath(const ShapeObj &o, bool *closed) const;
    void paintShapeObj(QPainter &p, const ShapeObj &o) const;
    QRect rasterizeShapeObj(QImage &target, const ShapeObj &o) const;
    void paintShapeOverlay(QPainter &p, const QRect &evRect) const;
    QPointF frameHandleWidget(const ShapeObj &o, int idx) const;
    QPointF rotateHandleWidget(const ShapeObj &o) const;
    ShapeHit shapeHitTest(const QPointF &wp) const;
    void startShape(const QPointF &sp, Qt::MouseButton button);
    void updateCreation(const QPointF &sp);
    void finishCreation();
    void closePolygon();
    void shapePress(const QPointF &wp, const QPointF &ip);
    void shapeDrag(const QPointF &wp, const QPointF &ip);
    void shapeRelease(const QPointF &wp);
    void shapeHover(const QPointF &wp, const QPointF &ip);
    void nudgeShape(int dx, int dy);
    bool hasPendingShape() const { return m_obj.active; }
    void cancelPending();   // descarta a forma pendente
    void finishPending();   // confirma a forma pendente (ou descarta, se a criação não terminou)

    // ---- outras ferramentas
    void bucketFill(const QPoint &seed, const QColor &color);
    void pickColor(const QPointF &ip, bool primary);
    void layoutText(QTextLayout &lay, const ShapeObj &o) const;
    bool textKey(QKeyEvent *e);                         // digitação na caixa de texto em edição
    void textSetCaretAt(const QPointF &wp);
    bool textEditing() const { return m_obj.active && m_obj.editing && m_obj.kind == Tool::Text; }

    // ---- seleção
    QRect selectionRect() const;
    QPoint clampToImage(const QPoint &p) const;
    void setHasSelection(bool on);
    void liftSelection(bool copyOnly);
    void commitSelection();
    void selectionPress(const QPointF &wp, const QPointF &ip);
    void selectionHover(const QPointF &wp, const QPoint &pix);
    bool selectionContains(const QPoint &pix) const;
    int selectionHandleAt(const QPointF &wp) const;
    QPointF selectionHandleWidget(int i) const;
    QImage maskedSelectionCopy() const;
    void setFloat(const QImage &img);
    void refreshFloat();
    void transformSelection(const std::function<QImage(const QImage &)> &fn);
    void paintSelectionOverlay(QPainter &p) const;
    void paintFilterPreview(QPainter &p) const;
    void recomputeFilterPreview();
    void selectionMove(const QPoint &pix);
    void selectionRelease();
    QImage selectionImage() const;

    // ---- estado: ferramentas
    Tool m_tool = Tool::Brush;
    QColor m_primary{Qt::black};
    QColor m_secondary{Qt::white};
    int m_brushSize = 8;
    qreal m_opacity = 1.0;
    qreal m_hardness = 1.0;
    TipShape m_tipShape = TipShape::Round;
    qreal m_tipAspect = 1.0;
    qreal m_tipAngle = 0.0;
    bool m_tipFollow = false;
    qreal m_tipDir = 0.0;          // direção suavizada do traço (rad)
    bool m_tipDirValid = false;
    bool m_antialias = true;
    ShapeFill m_shapeFill = ShapeFill::Outline;
    Qt::PenStyle m_lineStyle = Qt::SolidLine;
    int m_cornerRadius = 24;
    int m_polySides = 6;
    int m_starPoints = 5;
    qreal m_shapeRot = 0.0;
    qreal m_starInner = 0.382;
    int m_tolerance = 24;
    bool m_contiguous = true;
    QFont m_font;
    bool m_textOpaque = false;
    bool m_pressureEnabled = true;
    bool m_grid = false;
    int m_gridStep = 1;
    QColor m_gridColor = QColor(128, 128, 128, 90);
    qreal m_gridMinZoom = 8.0;

    // ---- estado: documento
    QImage m_image;
    QImage m_layer;
    QImage m_base;
    QVector<QImage> m_undo;
    QVector<QImage> m_redo;
    bool m_modified = false;

    // ---- estado: vista
    qreal m_zoom = 1.0;
    QPointF m_offset;
    bool m_pendingFit = true;
    bool m_pendingShrink = true;
    QPixmap m_checker;
    bool m_panning = false;
    Qt::MouseButton m_panButton = Qt::NoButton;
    QPointF m_panLast;
    bool m_spaceHeld = false;

    // ---- estado: interação
    bool m_mouseDown = false;
    Qt::MouseButton m_activeButton = Qt::NoButton;
    Qt::KeyboardModifiers m_mods;
    qreal m_pressure = 1.0;
    QPointF m_lastPos;
    QPointF m_hover;
    bool m_hasHover = false;
    QRect m_lastCursorRect;
    QColor m_strokeColor;
    QColor m_fillColor;

    // ---- estado: traço
    bool m_stroking = false;
    QPainter::CompositionMode m_strokeMode = QPainter::CompositionMode_SourceOver;
    qreal m_strokeOpacity = 1.0;
    QRect m_strokeBounds;
    qreal m_stampDist = 0.0;
    QTimer m_airTimer;

    // ---- estado: pincel a óleo (cerdas + mistura de cor com o que já está na tela)
    struct Bristle { QPointF off; float jitter; float reach; float width; };
    QVector<Bristle> m_bristles;
    float m_mix[3] = {0, 0, 0};
    qreal m_strokeLen = 0.0;
    QImage m_wet;   // 0..255: quanto cada pixel ainda está "molhado" (tinta a óleo recém-aplicada)

    // ---- estado: formas
    ShapeObj m_obj;
    ShapeOp m_shapeOp = ShapeOp::None;
    ShapeHit m_opHit;
    ShapeObj m_opStart;
    QPointF m_opAnchor;

    // ---- estado: seleção
    bool m_hasSel = false;
    QRect m_selRect;
    bool m_selFloating = false;
    QImage m_floatImage;          // o que se vê (com transparência aplicada)
    QImage m_floatSrc;            // os pixels levantados, sem a chave de transparência
    QPainterPath m_selPath;       // seleção livre (vazio = retângulo)
    QVector<QPointF> m_freePts;
    struct FilterPreview {
        bool active = false;
        Filter filter = Filter::GaussianBlur;
        FilterParams params;
        QRect rect;
        QImage src, result, shown;
    } m_fp;
    QTimer m_fpTimer;
    bool m_fpInit = false;
    bool m_selTransparent = false;
    bool m_selFillBg = false;
    QColor m_workspace;
    bool m_magDrag = false;
    QPointF m_magStart, m_magEnd;
    QRgb m_selBg = 0xffffffff;
    int m_selHandle = -1;
    QRect m_resizeRect;
    QImage m_resizeSrc;
    QPoint m_floatPos;
    QImage m_preLift;
    SelDrag m_selDrag = SelDrag::None;
    QPoint m_selAnchor;
    QPoint m_moveOffset;
    bool m_copyOnLift = false;
};
