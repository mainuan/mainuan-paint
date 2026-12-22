#include "MainWindow.h"
#include <QRegularExpression>
#include <QLabel>
#include <QLinearGradient>

#include "Dialogs.h"
#include "Icons.h"
#include "ui_MainWindow.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QWidgetAction>

#include <cmath>
#include <memory>

namespace {

const QMap<PaintCanvas::Tool, QString> &brushNames()
{
    using T = PaintCanvas::Tool;
    static const QMap<T, QString> m = {
        {T::Brush, QObject::tr("Pincel")}, {T::Calligraphy, QObject::tr("Pincel caligráfico")}, {T::Airbrush, QObject::tr("Aerógrafo")},
        {T::Oil, QObject::tr("Tinta a óleo")}, {T::Crayon, QObject::tr("Giz de cera")}, {T::Marker, QObject::tr("Marca-texto")},
        {T::Graphite, QObject::tr("Lápis grafite")}, {T::Charcoal, QObject::tr("Carvão")}, {T::Watercolor, QObject::tr("Aquarela")}};
    return m;
}

bool isBrushTool(PaintCanvas::Tool t) { return brushNames().contains(t); }
bool isSelectTool(PaintCanvas::Tool t) { return t == PaintCanvas::Tool::SelectRect || t == PaintCanvas::Tool::SelectFree; }

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    m_canvas = ui->canvas;
    m_canvas->setWorkspaceColor(QColor(0xa7, 0xb9, 0xd3));
    setWindowIcon(Icons::action(Icons::Action::App));

    // o botão do aplicativo e o acesso rápido ficam na linha das guias, como no Paint 7
    ui->ribbon->setCornerWidget(ui->btnAppMenu, Qt::TopLeftCorner);
    ui->ribbon->setCornerWidget(ui->quickAccess, Qt::TopRightCorner);
    ui->btnAppMenu->show();
    ui->quickAccess->show();

    setupShortcuts();
    setupIcons();
    setupAppMenu();
    setupClipboardAndImage();
    setupTools();
    setupShapes();
    setupSizeAndColors();
    setupOptionsBar();
    setupViewTab();
    setupFiltersTab();
    setupStatusBar();
    ui->ribbon->setFixedHeight(ui->ribbon->sizeHint().height());   // faixa na menor altura possível (sem legendas dos grupos)

    connect(m_canvas, &PaintCanvas::primaryColorChanged, this, [this] { updateColorButtons(); });
    connect(m_canvas, &PaintCanvas::secondaryColorChanged, this, [this] { updateColorButtons(); });
    connect(m_canvas, &PaintCanvas::historyChanged, this, &MainWindow::updateActions);
    connect(m_canvas, &PaintCanvas::selectionChanged, this, &MainWindow::updateActions);
    connect(m_canvas, &PaintCanvas::modifiedChanged, this, &MainWindow::updateWindowTitle);
    connect(m_canvas, &PaintCanvas::toolChanged, this, [this](Tool t) {
        selectToolButton(t);
        updateToolOptionVisibility(t);
    });
    connect(m_canvas, &PaintCanvas::shapeEditingChanged, this, [this](bool on) {
        showHint(on ? tr("Forma editável: arraste para mover, use as alças para redimensionar/girar, ajuste cores e opções ao vivo. Enter confirma, Esc cancela.")
                    : QString());
    });

    m_canvas->newImage(QSize(1024, 640), Qt::white);              // começa com fundo branco
    m_canvas->setPrimaryColor(Qt::black);
    m_canvas->setSecondaryColor(Qt::white);
    updateColorButtons();
    selectToolButton(m_canvas->tool());
    updateToolOptionVisibility(m_canvas->tool());
    updateActions();
    updateWindowTitle();
    resize(1280, 820);
    m_canvas->setFocus();
}

MainWindow::~MainWindow() { delete ui; }

// ------------------------------------------------------------------ montagem

void MainWindow::setupIcons()
{
    using A = Icons::Action;
    auto set = [](QAbstractButton *b, const QIcon &i, int sz) { b->setIcon(i); b->setIconSize(QSize(sz, sz)); };
    set(ui->btnAppMenu, Icons::action(A::Save, 16), 16);
    ui->btnAppMenu->setIcon(QIcon());                              // o botão azul mostra só o texto
    set(ui->btnQaSave, Icons::action(A::Save, 16), 16);
    set(ui->btnQaUndo, Icons::action(A::Undo, 16), 16);
    set(ui->btnQaRedo, Icons::action(A::Redo, 16), 16);
    set(ui->btnPaste, Icons::action(A::Paste), 32);
    set(ui->btnCut, Icons::action(A::Cut, 16), 16);
    set(ui->btnCopy, Icons::action(A::Copy, 16), 16);
    set(ui->btnSelect, Icons::action(A::Select), 32);
    set(ui->btnCrop, Icons::action(A::Crop, 16), 16);
    set(ui->btnResize, Icons::action(A::Resize, 16), 16);
    set(ui->btnRotate, Icons::action(A::Rotate, 16), 16);
    set(ui->btnBrushes, Icons::tool(Tool::Brush), 32);
    set(ui->btnOutline, Icons::action(A::Outline, 16), 16);
    set(ui->btnFillMode, Icons::action(A::Fill, 16), 16);
    set(ui->btnSize, Icons::action(A::Size), 32);
    set(ui->btnEditColors, Icons::action(A::EditColors), 32);
    set(ui->btnZoomIn, Icons::action(A::ZoomIn), 32);
    set(ui->btnZoomOut, Icons::action(A::ZoomOut), 32);
    set(ui->btnZoomActual, Icons::action(A::ZoomActual), 32);
    set(ui->btnZoomFit, Icons::action(A::ZoomFit), 32);
    set(ui->btnFullScreen, Icons::action(A::FullScreen), 32);
}

void MainWindow::setupShortcuts()
{
    auto mk = [this](const QString &text, const QKeySequence &ks, auto slot) {
        auto *a = new QAction(text, this);
        a->setShortcut(ks);
        a->setShortcutContext(Qt::WindowShortcut);
        addAction(a);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };
    m_undoAct = mk(tr("Desfazer"), QKeySequence::Undo, [this] { m_canvas->undo(); });
    m_redoAct = mk(tr("Refazer"), QKeySequence::Redo, [this] { m_canvas->redo(); });
    m_cutAct = mk(tr("Recortar"), QKeySequence::Cut, [this] { m_canvas->cut(); });
    m_copyAct = mk(tr("Copiar"), QKeySequence::Copy, [this] { m_canvas->copy(); });
    m_pasteAct = mk(tr("Colar"), QKeySequence::Paste, [this] { m_canvas->paste(); });
    m_deleteAct = mk(tr("Excluir"), QKeySequence::Delete, [this] { m_canvas->deleteSelection(); });
    m_cropAct = mk(tr("Cortar"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_X), [this] { m_canvas->cropToSelection(); });
    m_saveAct = mk(tr("Salvar"), QKeySequence::Save, [this] { save(); });
    auto *redo2 = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y), this);
    connect(redo2, &QShortcut::activated, this, [this] { m_canvas->redo(); });

    mk(tr("Novo"), QKeySequence::New, [this] { newFile(); });
    mk(tr("Abrir"), QKeySequence::Open, [this] { openFile(); });
    mk(tr("Salvar como"), QKeySequence::SaveAs, [this] { saveAs(); });
    mk(tr("Selecionar tudo"), QKeySequence::SelectAll, [this] { m_canvas->selectAll(); });
    mk(tr("Desmarcar"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A), [this] { m_canvas->deselect(); });
    mk(tr("Trocar cores"), QKeySequence(Qt::Key_X), [this] { m_canvas->swapColors(); });
    mk(tr("Redimensionar e inclinar"), QKeySequence(Qt::CTRL | Qt::Key_W), [this] { resizeAndSkew(); });
    mk(tr("Ampliar"), QKeySequence::ZoomIn, [this] { m_canvas->zoomIn(); });
    mk(tr("Reduzir"), QKeySequence::ZoomOut, [this] { m_canvas->zoomOut(); });
    mk(tr("100%"), QKeySequence(Qt::CTRL | Qt::Key_0), [this] { m_canvas->zoomActual(); });
    mk(tr("Ajustar"), QKeySequence(Qt::CTRL | Qt::Key_9), [this] { m_canvas->zoomFit(false); });
    mk(tr("Tela cheia"), QKeySequence(Qt::Key_F11), [this] { ui->btnFullScreen->click(); });
    mk(tr("Inverter cores"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I), [this] { m_canvas->invertColors(); });

    // letras de ferramenta
    const struct { const char *key; Tool t; } keys[] = {
        {"P", Tool::Pencil}, {"B", Tool::Brush}, {"M", Tool::Marker}, {"C", Tool::Calligraphy}, {"A", Tool::Airbrush},
        {"E", Tool::Eraser}, {"G", Tool::Bucket}, {"I", Tool::Eyedropper}, {"T", Tool::Text}, {"L", Tool::Line},
        {"R", Tool::Rectangle}, {"O", Tool::Ellipse}, {"S", Tool::SelectRect}, {"Z", Tool::Magnifier}};
    for (const auto &k : keys) {
        auto *sc = new QShortcut(QKeySequence(QString::fromLatin1(k.key)), this);
        connect(sc, &QShortcut::activated, this, [this, t = k.t] { m_canvas->setTool(t); });
    }
}

void MainWindow::setupAppMenu()
{
    auto *menu = new QMenu(this);
    menu->addAction(Icons::action(Icons::Action::New, 16), tr("Novo…\tCtrl+N"), this, [this] { newFile(); });
    menu->addAction(Icons::action(Icons::Action::Open, 16), tr("Abrir…\tCtrl+O"), this, [this] { openFile(); });
    menu->addSeparator();
    menu->addAction(Icons::action(Icons::Action::Save, 16), tr("Salvar\tCtrl+S"), this, [this] { save(); });
    menu->addAction(tr("Salvar como…\tCtrl+Shift+S"), this, [this] { saveAs(); });
    menu->addSeparator();
    menu->addAction(tr("Sair"), this, &QWidget::close);
    ui->btnAppMenu->setMenu(menu);

    connect(ui->btnQaSave, &QToolButton::clicked, this, [this] { save(); });
    connect(ui->btnQaUndo, &QToolButton::clicked, m_canvas, &PaintCanvas::undo);
    connect(ui->btnQaRedo, &QToolButton::clicked, m_canvas, &PaintCanvas::redo);
}

QMenu *MainWindow::makeGalleryMenu(const QList<Tool> &tools, int columns, const QMap<Tool, QString> &names)
{
    auto *menu = new QMenu(this);
    auto *wa = new QWidgetAction(menu);
    auto *w = new QWidget;
    auto *grid = new QGridLayout(w);
    grid->setContentsMargins(4, 4, 4, 4);
    grid->setSpacing(2);
    int i = 0;
    for (Tool t : tools) {
        auto *b = new QToolButton;
        b->setProperty("role", "ribbonSmall");
        b->setIcon(Icons::tool(t, 32));
        b->setIconSize(QSize(32, 32));
        b->setFixedSize(46, 46);
        b->setAutoRaise(true);
        b->setToolTip(names.value(t));
        connect(b, &QToolButton::clicked, this, [this, menu, t] { menu->close(); m_canvas->setTool(t); });
        grid->addWidget(b, i / columns, i % columns);
        ++i;
    }
    wa->setDefaultWidget(w);
    menu->addAction(wa);
    return menu;
}

void MainWindow::setupClipboardAndImage()
{
    connect(ui->btnPaste, &QToolButton::clicked, m_canvas, &PaintCanvas::paste);
    {
        auto *pm = new QMenu(this);
        pm->addAction(tr("Colar"), QKeySequence::Paste, m_canvas, &PaintCanvas::paste);
        pm->addAction(tr("Inserir imagem de arquivo…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I), this, &MainWindow::insertImageFromFile);
        ui->btnPaste->setMenu(pm);
    }
    connect(ui->btnCut, &QToolButton::clicked, m_canvas, &PaintCanvas::cut);
    connect(ui->btnCopy, &QToolButton::clicked, m_canvas, &PaintCanvas::copy);
    connect(ui->btnCrop, &QToolButton::clicked, m_canvas, &PaintCanvas::cropToSelection);

    // Selecionar: o botão ativa a última seleção usada; a seta abre o menu
    auto *sel = new QMenu(this);
    sel->addAction(Icons::tool(Tool::SelectRect, 16), tr("Seleção retangular"), this, [this] { m_canvas->setTool(Tool::SelectRect); });
    sel->addAction(Icons::tool(Tool::SelectFree, 16), tr("Seleção livre"), this, [this] { m_canvas->setTool(Tool::SelectFree); });
    sel->addSeparator();
    sel->addAction(tr("Selecionar tudo"), this, [this] { m_canvas->selectAll(); });
    sel->addAction(tr("Desmarcar"), this, [this] { m_canvas->deselect(); });
    sel->addAction(tr("Excluir seleção"), this, [this] { m_canvas->deleteSelection(); });
    sel->addSeparator();
    QAction *transp = sel->addAction(tr("Seleção transparente (ignora a cor 2)"));
    transp->setCheckable(true);
    connect(transp, &QAction::toggled, m_canvas, &PaintCanvas::setSelectionTransparent);
    QAction *fillBg = sel->addAction(tr("Mover seleção deixa a cor 2 (em vez de transparente)"));
    fillBg->setCheckable(true);
    connect(fillBg, &QAction::toggled, m_canvas, &PaintCanvas::setSelectionFillsBackground);
    ui->btnSelect->setMenu(sel);
    connect(ui->btnSelect, &QToolButton::clicked, this, [this] { m_canvas->setTool(m_lastSelect); });

    auto *rs = new QMenu(this);
    rs->addAction(tr("Redimensionar e inclinar…\tCtrl+W"), this, [this] { resizeAndSkew(); });
    rs->addAction(tr("Tamanho da tela…"), this, [this] { canvasSize(); });
    ui->btnResize->setMenu(rs);

    auto *rot = new QMenu(this);
    rot->addAction(tr("Girar 90° à direita"), this, [this] { m_canvas->rotate90(true); });
    rot->addAction(tr("Girar 90° à esquerda"), this, [this] { m_canvas->rotate90(false); });
    rot->addAction(tr("Girar 180°"), this, [this] { m_canvas->rotate180(); });
    rot->addSeparator();
    rot->addAction(tr("Virar verticalmente"), this, [this] { m_canvas->flipVertical(); });
    rot->addAction(tr("Virar horizontalmente"), this, [this] { m_canvas->flipHorizontal(); });
    rot->addSeparator();
    rot->addAction(tr("Girar a seleção livremente…"), this, [this] {
        bool ok = false;
        const double d = QInputDialog::getDouble(this, tr("Girar seleção"), tr("Ângulo (graus):"), 15, -360, 360, 1, &ok);
        if (ok) m_canvas->rotateSelection(d);
    });
    ui->btnRotate->setMenu(rot);
}

void MainWindow::setupTools()
{
    m_toolGroup = new QButtonGroup(this);
    m_toolGroup->setExclusive(true);
    const struct { QAbstractButton *b; Tool t; int icon; } tools[] = {
        {ui->btnPencil, Tool::Pencil, 24}, {ui->btnFill, Tool::Bucket, 24}, {ui->btnText, Tool::Text, 24},
        {ui->btnEraser, Tool::Eraser, 24}, {ui->btnPicker, Tool::Eyedropper, 24}, {ui->btnMagnifier, Tool::Magnifier, 24}};
    for (const auto &d : tools) {
        d.b->setCheckable(true);
        d.b->setIcon(Icons::tool(d.t, d.icon));
        d.b->setIconSize(QSize(d.icon, d.icon));
        m_toolGroup->addButton(d.b);
        m_toolButtons.insert(d.t, d.b);
        connect(d.b, &QAbstractButton::clicked, this, [this, t = d.t] { m_canvas->setTool(t); });
    }
    // os botões-galeria também participam do grupo exclusivo (mostram qual família está ativa)
    ui->btnBrushes->setCheckable(true);
    ui->btnSelect->setCheckable(true);
    m_toolGroup->addButton(ui->btnBrushes);
    m_toolGroup->addButton(ui->btnSelect);

    ui->btnBrushes->setMenu(makeGalleryMenu({Tool::Brush, Tool::Calligraphy, Tool::Airbrush, Tool::Oil, Tool::Crayon,
                                             Tool::Marker, Tool::Graphite, Tool::Charcoal, Tool::Watercolor}, 3, brushNames()));
}

void MainWindow::setupShapes()
{
    const struct { QToolButton *b; Tool t; } shapes[] = {
        {ui->shapeLine, Tool::Line}, {ui->shapeCurve, Tool::Curve}, {ui->shapeEllipse, Tool::Ellipse}, {ui->shapeRect, Tool::Rectangle},
        {ui->shapeRoundRect, Tool::RoundedRect}, {ui->shapePolygon, Tool::Polygon}, {ui->shapeTriangle, Tool::Triangle},
        {ui->shapeRightTriangle, Tool::RightTriangle}, {ui->shapeDiamond, Tool::Diamond}, {ui->shapePentagon, Tool::Pentagon},
        {ui->shapeRegular, Tool::RegularPolygon}, {ui->shapeArrow, Tool::Arrow}, {ui->shapeStar, Tool::Star}};
    for (const auto &d : shapes) {
        d.b->setIcon(Icons::tool(d.t, 18));
        d.b->setIconSize(QSize(18, 18));
        m_toolGroup->addButton(d.b);
        m_toolButtons.insert(d.t, d.b);
        connect(d.b, &QAbstractButton::clicked, this, [this, t = d.t] { m_canvas->setTool(t); });
    }

    // Contorno: sem contorno + estilo da linha
    auto *outline = new QMenu(this);
    QAction *noOutline = outline->addAction(tr("Sem contorno"));
    noOutline->setCheckable(true);
    outline->addSeparator();
    auto *styleGroup = new QActionGroup(this);
    const struct { const char *name; Qt::PenStyle s; } styles[] = {
        {"Contínua", Qt::SolidLine}, {"Tracejada", Qt::DashLine}, {"Pontilhada", Qt::DotLine}, {"Traço-ponto", Qt::DashDotLine}};
    for (const auto &st : styles) {
        QAction *a = outline->addAction(tr(st.name));
        a->setCheckable(true);
        a->setChecked(st.s == Qt::SolidLine);
        styleGroup->addAction(a);
        connect(a, &QAction::triggered, this, [this, s = st.s] { m_lineStyle = s; m_canvas->setLineStyle(s); });
    }
    ui->btnOutline->setMenu(outline);
    connect(noOutline, &QAction::toggled, this, [this](bool off) { m_outlineOn = !off; applyShapeFill(); });

    // Preenchimento
    auto *fill = new QMenu(this);
    auto *fillGroup = new QActionGroup(this);
    QAction *noFill = fill->addAction(tr("Sem preenchimento"));
    QAction *solid = fill->addAction(tr("Cor sólida (cor 2)"));
    for (QAction *a : {noFill, solid}) { a->setCheckable(true); fillGroup->addAction(a); }
    noFill->setChecked(true);
    ui->btnFillMode->setMenu(fill);
    connect(solid, &QAction::toggled, this, [this](bool on) { m_fillOn = on; applyShapeFill(); });
}

void MainWindow::applyShapeFill()
{
    if (!m_outlineOn && !m_fillOn) m_outlineOn = true;           // alguma das duas precisa existir
    PaintCanvas::ShapeFill f = PaintCanvas::ShapeFill::Outline;
    if (m_outlineOn && m_fillOn) f = PaintCanvas::ShapeFill::OutlineAndFill;
    else if (!m_outlineOn && m_fillOn) f = PaintCanvas::ShapeFill::FillOnly;
    m_canvas->setShapeFill(f);
}

void MainWindow::setupSizeAndColors()
{
    // Tamanho: amostras de espessura
    auto *sizeMenu = new QMenu(this);
    for (int px : {1, 2, 3, 5, 8, 12, 20, 32, 64}) {
        sizeMenu->addAction(Icons::sizeLine(px), tr("%1 px").arg(px), this, [this, px] { ui->spinSize->setValue(px); });
    }
    ui->btnSize->setMenu(sizeMenu);

    // Cor 1 / Cor 2: quem estiver marcado recebe os cliques da paleta
    auto *colorGroup = new QButtonGroup(this);
    colorGroup->setExclusive(true);
    colorGroup->addButton(ui->btnColor1);
    colorGroup->addButton(ui->btnColor2);
    ui->btnColor1->setChecked(true);
    m_colorTarget = ui->btnColor1;
    connect(ui->btnColor1, &QToolButton::clicked, this, [this] { m_colorTarget = ui->btnColor1; });
    connect(ui->btnColor2, &QToolButton::clicked, this, [this] { m_colorTarget = ui->btnColor2; });
    connect(ui->btnEditColors, &QToolButton::clicked, this, [this] { editColors(); });

    // paleta de 10 colunas: duas linhas fixas (as cores do Paint 7) e uma linha de cores personalizadas
    static const char *kPalette[] = {
        "#000000", "#7f7f7f", "#880015", "#ed1c24", "#ff7f27", "#fff200", "#22b14c", "#00a2e8", "#3f48cc", "#a349a4",
        "#ffffff", "#c3c3c3", "#b97a57", "#ffaec9", "#ffc90e", "#efe4b0", "#b5e61d", "#99d9ea", "#7092be", "#c8bfe7"};
    auto *grid = new QGridLayout(ui->paletteHost);
    grid->setContentsMargins(2, 2, 2, 2);
    grid->setSpacing(1);
    auto makeSwatch = [this](const QColor &c) {
        auto *b = new QToolButton;
        b->setFixedSize(19, 19);
        b->setAutoRaise(false);
        b->setProperty("swatch", true);
        b->setStyleSheet(QStringLiteral("QToolButton { background-color: %1; border: 1px solid #6b7f9e; border-radius: 0; padding: 0; }"
                                        "QToolButton:hover { border: 2px solid #f0a000; }").arg(c.name()));
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(b, &QToolButton::customContextMenuRequested, this, [this, b] {
            m_canvas->setSecondaryColor(b->property("color").value<QColor>());
        });
        connect(b, &QToolButton::clicked, this, [this, b] { setSelectedColor(b->property("color").value<QColor>()); });
        b->setProperty("color", c);
        return b;
    };
    for (int i = 0; i < 20; ++i) grid->addWidget(makeSwatch(QColor(kPalette[i])), i / 10, i % 10);
    m_custom.fill(QColor(Qt::white), 10);
    for (int i = 0; i < 10; ++i) {
        QToolButton *b = makeSwatch(Qt::white);
        m_customSwatches << b;
        grid->addWidget(b, 2, i);
    }
}

void MainWindow::setSelectedColor(const QColor &c)
{
    if (m_colorTarget == ui->btnColor2) m_canvas->setSecondaryColor(c); else m_canvas->setPrimaryColor(c);
}

void MainWindow::editColors()
{
    const bool second = (m_colorTarget == ui->btnColor2);
    const QColor cur = second ? m_canvas->secondaryColor() : m_canvas->primaryColor();
    const QColor c = QColorDialog::getColor(cur, this, tr("Editar cores"), QColorDialog::ShowAlphaChannel);
    if (!c.isValid()) return;
    setSelectedColor(c);
    // guarda a cor numa das 10 posições personalizadas (circular)
    QToolButton *b = m_customSwatches.value(m_nextCustom);
    if (b) {
        b->setProperty("color", c);
        b->setStyleSheet(QStringLiteral("QToolButton { background-color: rgba(%1,%2,%3,%4); border: 1px solid #6b7f9e; border-radius: 0; padding: 0; }"
                                        "QToolButton:hover { border: 2px solid #f0a000; }").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha()));
        m_nextCustom = (m_nextCustom + 1) % m_customSwatches.size();
    }
}

void MainWindow::updateColorButtons()
{
    ui->btnColor1->setIcon(Icons::colorSwatch(m_canvas->primaryColor(), 32));
    ui->btnColor2->setIcon(Icons::colorSwatch(m_canvas->secondaryColor(), 32));
    ui->btnColor1->setIconSize(QSize(32, 32));
    ui->btnColor2->setIconSize(QSize(32, 32));
}

void MainWindow::setupOptionsBar()
{
    connect(ui->sliderSize, &QSlider::valueChanged, ui->spinSize, &QSpinBox::setValue);
    connect(ui->spinSize, &QSpinBox::valueChanged, this, [this](int v) {
        QSignalBlocker b(ui->sliderSize);
        ui->sliderSize->setValue(qMin(v, ui->sliderSize->maximum()));
        m_canvas->setBrushSize(v);
    });
    m_canvas->setBrushSize(ui->spinSize->value());
    connect(ui->sliderOpacity, &QSlider::valueChanged, this, [this](int v) { m_canvas->setOpacity(v / 100.0); });
    connect(ui->sliderHardness, &QSlider::valueChanged, this, [this](int v) { m_canvas->setHardness(v / 100.0); updateTipPreview(); });

    connect(ui->comboTip, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_canvas->setTipShape(i == 0 ? PaintCanvas::TipShape::Round : PaintCanvas::TipShape::Square);
        updateTipPreview();
    });
    ui->spinAspect->setToolTip(tr("Espessura em relação à largura: 100% = redondo/quadrado; menor = oval/retângulo"));
    connect(ui->spinAspect, &QSpinBox::valueChanged, this, [this](int v) { m_canvas->setTipAspect(v / 100.0); updateTipPreview(); });
    connect(ui->spinTipAngle, &QSpinBox::valueChanged, this, [this](int v) { m_canvas->setTipAngle(v); updateTipPreview(); });
    connect(ui->chkFollow, &QCheckBox::toggled, this, [this](bool on) { m_canvas->setTipFollowsStroke(on); updateTipPreview(); });
    updateTipPreview();

    connect(ui->spinRadius, &QSpinBox::valueChanged, m_canvas, &PaintCanvas::setCornerRadius);
    ui->spinRot->setToolTip(tr("Rotação da forma (também pela alça circular acima da forma)"));
    connect(ui->spinRot, &QSpinBox::valueChanged, m_canvas, [this](int v) { m_canvas->setShapeRotation(v); });
    connect(m_canvas, &PaintCanvas::shapeRotationChanged, ui->spinRot, [this](int v) {
        QSignalBlocker b(ui->spinRot);
        ui->spinRot->setValue(((v % 360) + 360) % 360);
    });
    connect(ui->spinSides, &QSpinBox::valueChanged, m_canvas, &PaintCanvas::setPolygonSides);
    connect(ui->spinStarPoints, &QSpinBox::valueChanged, m_canvas, &PaintCanvas::setStarPoints);
    ui->spinStarInner->setToolTip(tr("Raio interno em relação ao raio externo (o raio externo é a distância arrastada a partir do centro)"));
    connect(ui->spinStarInner, &QSpinBox::valueChanged, m_canvas, [this](int v) { m_canvas->setStarInnerRatio(v / 100.0); });
    connect(ui->spinTol, &QSpinBox::valueChanged, m_canvas, &PaintCanvas::setFillTolerance);
    connect(ui->chkContiguous, &QCheckBox::toggled, m_canvas, &PaintCanvas::setFillContiguous);

    connect(ui->comboFont, &QFontComboBox::currentFontChanged, this, [this] { applyFont(); });
    connect(ui->spinFontSize, &QSpinBox::valueChanged, this, [this] { applyFont(); });
    connect(ui->chkBold, &QCheckBox::toggled, this, [this] { applyFont(); });
    connect(ui->chkItalic, &QCheckBox::toggled, this, [this] { applyFont(); });
    connect(ui->chkTextOpaque, &QCheckBox::toggled, m_canvas, &PaintCanvas::setTextOpaque);
    applyFont();

    connect(ui->chkAA, &QCheckBox::toggled, m_canvas, &PaintCanvas::setAntialiasing);
    connect(ui->chkPressure, &QCheckBox::toggled, m_canvas, &PaintCanvas::setPressureEnabled);
}

void MainWindow::applyFont()
{
    QFont f = ui->comboFont->currentFont();
    f.setPixelSize(ui->spinFontSize->value());
    f.setBold(ui->chkBold->isChecked());
    f.setItalic(ui->chkItalic->isChecked());
    m_canvas->setTextFont(f);
}

void MainWindow::setupViewTab()
{
    connect(ui->btnZoomIn, &QToolButton::clicked, m_canvas, &PaintCanvas::zoomIn);
    connect(ui->btnZoomOut, &QToolButton::clicked, m_canvas, &PaintCanvas::zoomOut);
    connect(ui->btnZoomActual, &QToolButton::clicked, m_canvas, &PaintCanvas::zoomActual);
    connect(ui->btnZoomFit, &QToolButton::clicked, m_canvas, [this] { m_canvas->zoomFit(false); });
    connect(ui->chkGrid, &QCheckBox::toggled, m_canvas, &PaintCanvas::setGridVisible);
    connect(ui->spinGridStep, &QSpinBox::valueChanged, m_canvas, &PaintCanvas::setGridSpacing);
    connect(ui->spinGridZoom, &QSpinBox::valueChanged, m_canvas, [this](int v) { m_canvas->setGridMinZoom(v / 100.0); });
    ui->btnGridColor->setIcon(Icons::colorSwatch(m_canvas->gridColor(), 16));
    connect(ui->btnGridColor, &QToolButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_canvas->gridColor(), this, tr("Cor da grade"), QColorDialog::ShowAlphaChannel);
        if (!c.isValid()) return;
        m_canvas->setGridColor(c);
        ui->btnGridColor->setIcon(Icons::colorSwatch(c, 16));
    });
    connect(ui->chkStatus, &QCheckBox::toggled, ui->statusFrame, &QWidget::setVisible);
    connect(ui->chkOptions, &QCheckBox::toggled, ui->optionsBar, &QWidget::setVisible);
    ui->btnFullScreen->setCheckable(true);
    connect(ui->btnFullScreen, &QToolButton::toggled, this, [this](bool on) { if (on) showFullScreen(); else showNormal(); });
}

void MainWindow::setupFiltersTab()
{
    using Fl = PaintCanvas::Filter;
    using A = Icons::Action;
    using Demo = std::function<QImage(const QImage &)>;
    struct Entry { QString text; QIcon icon; std::function<void()> fn; Demo demo; };

    // imagem de exemplo (fundo transparente, para que sombra e brilho apareçam)
    {
        const QSize px(320, 176);
        m_sample = QImage(px, QImage::Format_ARGB32_Premultiplied);
        m_sample.fill(Qt::transparent);
        QPainter p(&m_sample);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(5, 0); p.scale(0.88, 0.88);
        p.setPen(QPen(QColor(40, 40, 60), 3));
        QLinearGradient g1(30, 40, 110, 170); g1.setColorAt(0, QColor(255, 210, 60)); g1.setColorAt(1, QColor(230, 90, 30));
        p.setBrush(g1);
        p.drawPolygon(QPolygonF({QPointF(20, 175), QPointF(75, 35), QPointF(130, 175)}));
        QRadialGradient g2(QPointF(165, 85), 60); g2.setColorAt(0, QColor(120, 200, 255)); g2.setColorAt(1, QColor(30, 90, 200));
        p.setBrush(g2);
        p.drawEllipse(QPointF(190, 100), 55, 55);
        QLinearGradient g3(250, 50, 330, 170); g3.setColorAt(0, QColor(130, 220, 120)); g3.setColorAt(1, QColor(20, 140, 70));
        p.setBrush(g3);
        p.drawRect(QRectF(258, 55, 80, 80));
        p.setBrush(QColor(220, 60, 120)); p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(298, 165), 14, 14);
    }

    auto fill = [this](QGridLayout *g, const QList<Entry> &items) {
        for (int i = 0; i < items.size(); ++i) {
            auto *b = new QToolButton;
            b->setProperty("role", "ribbonSmall");
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            b->setIcon(items[i].icon);
            b->setIconSize(QSize(16, 16));
            b->setText(items[i].text);
            b->setAutoRaise(true);
            b->setMinimumWidth(b->fontMetrics().horizontalAdvance(items[i].text) + 40);
            b->setFixedHeight(22);
            b->setStyleSheet(QStringLiteral("QToolButton { text-align: left; }"));
            m_sampleDemos << items[i].demo;
            b->setProperty("demo", int(m_sampleDemos.size() - 1));
            b->installEventFilter(this);
            connect(b, &QToolButton::clicked, this, items[i].fn);
            g->addWidget(b, i % 3, i / 3);
        }
    };
    auto filterEntry = [this](Fl f) {
        return Entry{PaintCanvas::filterInfo(f).name + QStringLiteral("…"), Icons::filter(f), [this, f] { openFilterDialog(f); },
                     [f](const QImage &img) { return PaintCanvas::applyFilterToImage(f, img, PaintCanvas::defaultFilterParams(f)); }};
    };
    fill(ui->gFilterColor, {
        {tr("Inverter cores"), Icons::action(A::FilterColor, 16), [this] { m_canvas->invertColors(); },
         [](const QImage &img) { QImage r = img; r.invertPixels(QImage::InvertRgb); return r; }},
        {tr("Tons de cinza"), Icons::action(A::FilterColor, 16), [this] { m_canvas->grayscale(); },
         [](const QImage &img) {
             QImage r = img.convertToFormat(QImage::Format_ARGB32);
             for (int y = 0; y < r.height(); ++y) {
                 QRgb *l = reinterpret_cast<QRgb *>(r.scanLine(y));
                 for (int x = 0; x < r.width(); ++x) { const int v = qGray(l[x]); l[x] = qRgba(v, v, v, qAlpha(l[x])); }
             }
             return r.convertToFormat(QImage::Format_ARGB32_Premultiplied);
         }},
        filterEntry(Fl::BrightnessContrast), filterEntry(Fl::HueSaturation), filterEntry(Fl::ColorBalance),
        filterEntry(Fl::Levels), filterEntry(Fl::Sepia), filterEntry(Fl::Posterize), filterEntry(Fl::Threshold)});
    fill(ui->gFilterBlur, {filterEntry(Fl::GaussianBlur), filterEntry(Fl::BoxBlur), filterEntry(Fl::MotionBlur),
                           filterEntry(Fl::Sharpen), filterEntry(Fl::Denoise)});
    fill(ui->gFilterFx, {filterEntry(Fl::Pixelate), filterEntry(Fl::Noise), filterEntry(Fl::Vignette),
                         filterEntry(Fl::Emboss), filterEntry(Fl::EdgeDetect), filterEntry(Fl::Sketch)});
    fill(ui->gFilterShadow, {filterEntry(Fl::DropShadow), filterEntry(Fl::Glow)});

    showFilterSample(-1);
}

bool MainWindow::eventFilter(QObject *obj, QEvent *ev)
{
    if (auto *b = qobject_cast<QToolButton *>(obj)) {
        const QVariant d = b->property("demo");
        if (d.isValid()) {
            if (ev->type() == QEvent::Enter) showFilterSample(d.toInt());
            else if (ev->type() == QEvent::Leave) showFilterSample(-1);
        }
    }
    return QMainWindow::eventFilter(obj, ev);
}

void MainWindow::showFilterSample(int demo)
{
    QImage img = m_sample;
    if (demo >= 0 && demo < m_sampleDemos.size() && m_sampleDemos[demo]) img = m_sampleDemos[demo](m_sample);
    // composição sobre um xadrez claro, para que a transparência fique visível
    QImage out(m_sample.size(), QImage::Format_ARGB32_Premultiplied);
    QPainter p(&out);
    p.fillRect(out.rect(), Qt::white);
    for (int y = 0; y < out.height(); y += 16)
        for (int x = 0; x < out.width(); x += 16)
            if (((x + y) / 16) % 2) p.fillRect(x, y, 16, 16, QColor(232, 232, 232));
    p.drawImage(0, 0, img);
    p.end();
    QPixmap pm = QPixmap::fromImage(out);
    pm = pm.scaledToHeight((ui->lblFilterSample->maximumHeight() - 2) * 2, Qt::SmoothTransformation);
    pm.setDevicePixelRatio(2.0);
    for (QLabel *l : findChildren<QLabel *>(QRegularExpression(QStringLiteral("^lblFilterSample\\d*$"))))
        l->setPixmap(pm);
}

void MainWindow::insertImageFromFile()
{
    const QString fn = QFileDialog::getOpenFileName(this, tr("Inserir imagem"), QString(),
        tr("Imagens (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tif *.tiff *.ico);;Todos os arquivos (*)"));
    if (fn.isEmpty()) return;
    const QImage img(fn);
    if (img.isNull()) {
        QMessageBox::warning(this, tr("Inserir imagem"), tr("Não foi possível abrir \"%1\".").arg(QFileInfo(fn).fileName()));
        return;
    }
    m_canvas->insertImage(img);
    showHint(tr("Imagem inserida como seleção: arraste para mover, use as alças para redimensionar. Clique fora para confirmar."));
}

void MainWindow::setupStatusBar()
{
    ui->lblPos->setMinimumWidth(100);
    ui->lblSel->setMinimumWidth(100);
    ui->lblImgSize->setMinimumWidth(110);
    ui->lblZoom->setMinimumWidth(42);
    showHint(tr("Espaço ou botão do meio: mover a tela · Ctrl+roda: zoom · Shift: restringe forma/ângulo · Ctrl: forma a partir do centro"));

    auto updateSel = [this] {
        const QRect r = m_canvas->selectionBounds();
        ui->lblSel->setText(r.isValid() ? QStringLiteral("⬚ %1 × %2 px").arg(r.width()).arg(r.height()) : QString());
    };
    connect(m_canvas, &PaintCanvas::cursorPositionChanged, this, [this, updateSel](const QPoint &p) {
        ui->lblPos->setText(QStringLiteral("✛ %1, %2 px").arg(p.x()).arg(p.y()));
        updateSel();
    });
    connect(m_canvas, &PaintCanvas::cursorLeft, this, [this] { ui->lblPos->clear(); });
    connect(m_canvas, &PaintCanvas::selectionChanged, this, [updateSel] { updateSel(); });
    connect(m_canvas, &PaintCanvas::imageSizeChanged, this, [this](const QSize &s) {
        ui->lblImgSize->setText(QStringLiteral("▣ %1 × %2 px").arg(s.width()).arg(s.height()));
    });
    ui->lblImgSize->setText(QStringLiteral("▣ %1 × %2 px").arg(m_canvas->image().width()).arg(m_canvas->image().height()));

    connect(m_canvas, &PaintCanvas::zoomChanged, this, [this](qreal z) {
        ui->lblZoom->setText(QStringLiteral("%1%").arg(qRound(z * 100)));
        QSignalBlocker b(ui->sliderZoom);
        ui->sliderZoom->setValue(qBound(ui->sliderZoom->minimum(), qRound(z * 100), ui->sliderZoom->maximum()));
    });
    ui->lblZoom->setText(QStringLiteral("%1%").arg(qRound(m_canvas->zoom() * 100)));
    ui->sliderZoom->setValue(qBound(10, qRound(m_canvas->zoom() * 100), 800));
    connect(ui->sliderZoom, &QSlider::valueChanged, this, [this](int v) { m_canvas->setZoom(v / 100.0); });
    connect(ui->btnStatusZoomIn, &QToolButton::clicked, m_canvas, &PaintCanvas::zoomIn);
    connect(ui->btnStatusZoomOut, &QToolButton::clicked, m_canvas, &PaintCanvas::zoomOut);
}

void MainWindow::showHint(const QString &text) { ui->lblHint->setText(text); }

// ------------------------------------------------------------------ estado

void MainWindow::selectToolButton(Tool t)
{
    if (isBrushTool(t)) {
        m_lastBrush = t;
        ui->btnBrushes->setIcon(Icons::tool(t, 32));
        ui->btnBrushes->setChecked(true);
    } else if (isSelectTool(t)) {
        m_lastSelect = t;
        ui->btnSelect->setIcon(t == Tool::SelectFree ? Icons::tool(Tool::SelectFree, 32) : Icons::action(Icons::Action::Select, 32));
        ui->btnSelect->setChecked(true);
    } else if (QAbstractButton *b = m_toolButtons.value(t)) {
        b->setChecked(true);
    }
}

void MainWindow::updateToolOptionVisibility(Tool t)
{
    const bool freehand = t == Tool::Pencil || isBrushTool(t) || t == Tool::Eraser;
    const bool textured = t == Tool::Oil || t == Tool::Crayon || t == Tool::Graphite || t == Tool::Charcoal || t == Tool::Watercolor;
    const bool shape = t == Tool::Line || t == Tool::Curve || t == Tool::Rectangle || t == Tool::RoundedRect
                    || t == Tool::Ellipse || t == Tool::Triangle || t == Tool::RightTriangle || t == Tool::Diamond
                    || t == Tool::Pentagon || t == Tool::RegularPolygon || t == Tool::Star || t == Tool::Arrow
                    || t == Tool::Polygon;
    const bool framed = shape && t != Tool::Line && t != Tool::Curve && t != Tool::Arrow && t != Tool::Polygon;
    ui->optSize->setVisible(freehand || shape);
    ui->optOpacity->setVisible(freehand || shape || t == Tool::Bucket || t == Tool::Text);
    ui->optHardness->setVisible(t == Tool::Brush);
    ui->optTip->setVisible(textured || t == Tool::Brush || t == Tool::Marker || t == Tool::Eraser);
    ui->optCorner->setVisible(t == Tool::RoundedRect);
    ui->optRotation->setVisible(framed);
    ui->optPolygon->setVisible(t == Tool::RegularPolygon);
    ui->optStar->setVisible(t == Tool::Star);
    ui->optBucket->setVisible(t == Tool::Bucket);
    ui->optText->setVisible(t == Tool::Text);
    const bool aa = (freehand && t != Tool::Pencil && !textured) || shape || t == Tool::Text;
    ui->chkAA->setVisible(aa);
    ui->chkPressure->setVisible(freehand);
    ui->optGeneral->setVisible(aa || freehand);
}

void MainWindow::updateActions()
{
    const bool sel = m_canvas->hasSelection();
    m_undoAct->setEnabled(m_canvas->canUndo());
    m_redoAct->setEnabled(m_canvas->canRedo());
    m_cutAct->setEnabled(sel);
    m_copyAct->setEnabled(sel);
    m_deleteAct->setEnabled(true);
    m_cropAct->setEnabled(sel);
    ui->btnQaUndo->setEnabled(m_canvas->canUndo());
    ui->btnQaRedo->setEnabled(m_canvas->canRedo());
    ui->btnCut->setEnabled(sel);
    ui->btnCopy->setEnabled(sel);
    ui->btnCrop->setEnabled(sel);
}

void MainWindow::updateWindowTitle()
{
    const QString name = m_path.isEmpty() ? tr("Sem título") : QFileInfo(m_path).fileName();
    setWindowTitle(QStringLiteral("%1%2 - Mainuan Paint").arg(name, m_canvas->isModified() ? "*" : ""));
}

// Desenha a ponta atual (formato, proporção, ângulo); com "girar com o traço" mostra o traço indo para a direita.
void MainWindow::updateTipPreview()
{
    // Mesmo perfil do pincel macio do PaintCanvas::shapedDab: miolo opaco até d = dureza e queda linear até 0 na borda.
    // O traço de exemplo usa a ponta atual (formato, proporção, ângulo, "girar com o traço") e a dureza.
    const QSize S = ui->lblTipPreview->maximumSize();
    const int dpr = 2, W = S.width() * dpr, H = S.height() * dpr;
    const float hard = float(ui->sliderHardness->value()) / 100.f;
    const bool follow = ui->chkFollow->isChecked();
    const bool sq = m_canvas->tipShape() == PaintCanvas::TipShape::Square;
    const float A = 11.f * dpr, B = qMax(0.5f, A * float(m_canvas->tipAspect()));
    const float tipAng = float(m_canvas->tipAngle());

    QVector<float> alpha(W * H, 0.f);
    auto dab = [&](float cx, float cy, float angDeg) {
        const float th = qDegreesToRadians(angDeg), co = std::cos(th), si = std::sin(th);
        const float ex = A * std::abs(co) + B * std::abs(si) + 1, ey = A * std::abs(si) + B * std::abs(co) + 1;
        for (int y = qMax(0, int(cy - ey)); y <= qMin(H - 1, int(cy + ey)); ++y)
            for (int x = qMax(0, int(cx - ex)); x <= qMin(W - 1, int(cx + ex)); ++x) {
                const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
                const float u = (dx * co + dy * si) / A, v = (-dx * si + dy * co) / B;
                const float d = sq ? std::max(std::abs(u), std::abs(v)) : std::sqrt(u * u + v * v);
                if (d >= 1.f) continue;
                const float cov = d <= hard ? 1.f : 1.f - (d - hard) / (1.f - hard);
                float &dst = alpha[y * W + x];
                if (cov > dst) dst = cov;
            }
    };
    // curva em S, de ponta a ponta
    const float x0 = A + 6, x1 = W - A - 6, amp = H * 0.18f;
    const int steps = 220;
    float px = 0, py = 0;
    for (int i = 0; i <= steps; ++i) {
        const float t = float(i) / steps;
        const float x = x0 + (x1 - x0) * t, y = H / 2.f + amp * std::sin(t * 2.f * float(M_PI));
        const float dirDeg = i ? qRadiansToDegrees(std::atan2(y - py, x - px)) : 0.f;
        dab(x, y, follow ? dirDeg + 90.f + tipAng : tipAng);
        px = x; py = y;
    }

    QImage img(W, H, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    const QColor fg(0x2b, 0x3f, 0x5c);
    for (int y = 0; y < H; ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < W; ++x) {
            const float a = alpha[y * W + x];
            if (a <= 0.f) continue;
            row[x] = qRgb(int(255 + (fg.red() - 255) * a + 0.5f), int(255 + (fg.green() - 255) * a + 0.5f),
                          int(255 + (fg.blue() - 255) * a + 0.5f));
        }
    }
    QPixmap pm = QPixmap::fromImage(img);
    pm.setDevicePixelRatio(dpr);
    ui->lblTipPreview->setPixmap(pm);
}

// ------------------------------------------------------------------ arquivos

bool MainWindow::maybeSave()
{
    if (!m_canvas->isModified()) return true;
    const auto r = QMessageBox::warning(this, tr("QtPaint"), tr("A imagem foi modificada. Deseja salvar as alterações?"),
                                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (r == QMessageBox::Save) return save();
    return r == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (maybeSave()) e->accept(); else e->ignore();
}

void MainWindow::newFile()
{
    if (!maybeSave()) return;
    NewImageDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) return;
    const int bg = dlg.background();
    const QColor fill = bg == 0 ? QColor(Qt::transparent) : bg == 1 ? QColor(Qt::white) : m_canvas->secondaryColor();
    m_canvas->newImage(dlg.imageSize(), fill);
    m_path.clear();
    updateWindowTitle();
}

void MainWindow::openFile()
{
    if (!maybeSave()) return;
    const QString path = QFileDialog::getOpenFileName(this, tr("Abrir imagem"), QString(),
        tr("Imagens (*.png *.jpg *.jpeg *.bmp *.webp *.tif *.tiff *.gif);;Todos os arquivos (*)"));
    if (path.isEmpty()) return;
    QString err;
    if (!m_canvas->loadFromFile(path, &err)) {
        QMessageBox::warning(this, tr("Erro"), tr("Não foi possível abrir o arquivo:\n%1").arg(err));
        return;
    }
    m_path = path;
    updateWindowTitle();
}

bool MainWindow::save()
{
    if (m_path.isEmpty()) return saveAs();
    QString err;
    if (!m_canvas->saveToFile(m_path, &err)) {
        QMessageBox::warning(this, tr("Erro"), err);
        return false;
    }
    m_canvas->setModified(false);
    return true;
}

bool MainWindow::saveAs()
{
    QString selected;
    QString path = QFileDialog::getSaveFileName(this, tr("Salvar imagem"), m_path.isEmpty() ? QStringLiteral("imagem.png") : m_path,
        tr("PNG — mantém transparência (*.png);;WebP (*.webp);;JPEG — sem transparência (*.jpg *.jpeg);;BMP (*.bmp)"), &selected);
    if (path.isEmpty()) return false;
    if (QFileInfo(path).suffix().isEmpty()) path += QStringLiteral(".png");
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg") || ext == QLatin1String("bmp")) {
        const auto r = QMessageBox::question(this, tr("Transparência"),
            tr("Este formato não suporta transparência; as áreas transparentes ficarão brancas. Continuar?"));
        if (r != QMessageBox::Yes) return false;
    }
    QString err;
    if (!m_canvas->saveToFile(path, &err)) {
        QMessageBox::warning(this, tr("Erro"), err);
        return false;
    }
    m_path = path;
    m_canvas->setModified(false);
    updateWindowTitle();
    return true;
}

// "Redimensionar e inclinar" age na seleção, se houver, ou na imagem inteira — como no Paint.
void MainWindow::resizeAndSkew()
{
    const bool onSel = m_canvas->hasSelection();
    const QSize base = onSel ? m_canvas->selectionBounds().size() : m_canvas->image().size();
    ResizeSkewDialog dlg(base, ResizeSkewDialog::Mode::ResizeAndSkew, this);
    if (dlg.exec() != QDialog::Accepted) return;
    const QSize ns = dlg.newSize();
    if (ns != base) {
        if (onSel) m_canvas->scaleSelection(ns); else m_canvas->scaleImage(ns);
    }
    if (dlg.skewHorizontal() != 0 || dlg.skewVertical() != 0) m_canvas->skew(dlg.skewHorizontal(), dlg.skewVertical());
}

void MainWindow::canvasSize()
{
    ResizeSkewDialog dlg(m_canvas->image().size(), ResizeSkewDialog::Mode::CanvasSize, this);
    if (dlg.exec() == QDialog::Accepted) m_canvas->resizeCanvas(dlg.newSize());
}

// Diálogo de filtro genérico: os controles vêm de PaintCanvas::filterInfo e o resultado aparece
// ao vivo no canvas (pré-visualização) até confirmar ou cancelar.
void MainWindow::openFilterDialog(PaintCanvas::Filter f)
{
    const auto info = PaintCanvas::filterInfo(f);
    auto params = std::make_shared<PaintCanvas::FilterParams>(PaintCanvas::defaultFilterParams(f));

    QDialog dlg(this);
    dlg.setWindowTitle(info.name);
    auto *form = new QFormLayout(&dlg);
    for (int i = 0; i < info.params.size(); ++i) {
        const auto &pi = info.params[i];
        auto *row = new QWidget;
        auto *hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 0, 0, 0);
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setRange(0, 1000);
        auto *spin = new QDoubleSpinBox;
        spin->setRange(pi.min, pi.max);
        spin->setDecimals(pi.integer ? 0 : 2);
        spin->setSingleStep(pi.integer ? 1 : 0.1);
        spin->setValue(pi.def);
        auto toSlider = [pi](double v) { return int(std::lround((v - pi.min) / (pi.max - pi.min) * 1000.0)); };
        slider->setValue(toSlider(pi.def));
        hl->addWidget(slider, 1);
        hl->addWidget(spin);
        form->addRow(pi.label + QLatin1Char(':'), row);
        connect(slider, &QSlider::valueChanged, spin, [spin, pi](int s) { spin->setValue(pi.min + (pi.max - pi.min) * s / 1000.0); });
        connect(spin, &QDoubleSpinBox::valueChanged, &dlg, [this, slider, toSlider, params, i](double v) {
            QSignalBlocker b(slider);
            slider->setValue(toSlider(v));
            params->values[i] = v;
            m_canvas->updateFilterPreview(*params);
        });
    }
    if (info.usesColor) {
        auto *btn = new QToolButton;
        btn->setFixedSize(44, 22);
        auto paint = [btn, params] { btn->setStyleSheet(QStringLiteral("background-color:%1; border:1px solid #555;").arg(params->color.name())); };
        paint();
        form->addRow(tr("Cor:"), btn);
        connect(btn, &QToolButton::clicked, &dlg, [this, params, paint, &dlg] {
            const QColor c = QColorDialog::getColor(params->color, &dlg, tr("Cor"));
            if (!c.isValid()) return;
            params->color = c;
            paint();
            m_canvas->updateFilterPreview(*params);
        });
    }
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(box);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    m_canvas->beginFilterPreview(f, *params);
    if (dlg.exec() == QDialog::Accepted) m_canvas->commitFilterPreview();
    else m_canvas->cancelFilterPreview();
}
