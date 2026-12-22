#pragma once

#include "PaintCanvas.h"

#include <QMainWindow>
#include <QMap>
#include <QImage>
#include <QVector>
#include <functional>

class QAbstractButton;
class QAction;
class QButtonGroup;
class QToolButton;

namespace Ui { class MainWindow; }

// Janela de demonstração, inspirada no Paint do Windows 7: faixa de opções com guias, barra de opções da
// ferramenta, paleta de cores e barra de status. A interface vem de MainWindow.ui (Qt Designer); o
// PaintCanvas continua sendo apenas a superfície de desenho.
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    QImage m_sample;                                    // triângulo, círculo e quadrado
    QVector<std::function<QImage(const QImage &)>> m_sampleDemos;
    using Tool = PaintCanvas::Tool;

    // montagem (a estrutura estática está no .ui; aqui entram ícones, menus, galerias e ligações)
    void setupIcons();
    void setupAppMenu();
    void setupClipboardAndImage();
    void setupTools();
    void setupShapes();
    void setupSizeAndColors();
    void setupOptionsBar();
    void setupViewTab();
    void setupFiltersTab();
    void insertImageFromFile();
    void showFilterSample(int demo);   // -1 = original
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void setupStatusBar();
    void setupShortcuts();
    QMenu *makeGalleryMenu(const QList<Tool> &tools, int columns, const QMap<Tool, QString> &names);

    // estado da interface
    void selectToolButton(Tool t);
    void updateToolOptionVisibility(Tool t);
    void updateColorButtons();
    void updateActions();
    void updateWindowTitle();
    void updateTipPreview();
    void applyShapeFill();
    void applyFont();
    void setSelectedColor(const QColor &c);
    void editColors();
    void openFilterDialog(PaintCanvas::Filter f);
    void showHint(const QString &text);

    // arquivos
    bool maybeSave();
    bool save();
    bool saveAs();
    void openFile();
    void newFile();
    void resizeAndSkew();
    void canvasSize();

    Ui::MainWindow *ui = nullptr;
    PaintCanvas *m_canvas = nullptr;
    QString m_path;

    QButtonGroup *m_toolGroup = nullptr;
    QMap<Tool, QAbstractButton *> m_toolButtons;      // ferramentas com botão próprio na faixa
    Tool m_lastBrush = Tool::Brush;
    Tool m_lastSelect = Tool::SelectRect;

    QAction *m_undoAct = nullptr, *m_redoAct = nullptr, *m_cutAct = nullptr, *m_copyAct = nullptr,
            *m_pasteAct = nullptr, *m_deleteAct = nullptr, *m_cropAct = nullptr, *m_saveAct = nullptr;
    QToolButton *m_colorTarget = nullptr;              // Cor 1 ou Cor 2: quem recebe os cliques na paleta
    QVector<QColor> m_custom;                          // linha de cores personalizadas
    QVector<QToolButton *> m_customSwatches;
    int m_nextCustom = 0;

    bool m_outlineOn = true, m_fillOn = false;
    Qt::PenStyle m_lineStyle = Qt::SolidLine;
};
