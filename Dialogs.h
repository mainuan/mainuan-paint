#pragma once

#include <QDialog>
#include <QSize>

namespace Ui { class NewImageDialog; class ResizeSkewDialog; }

// "Nova imagem": tamanho e fundo (0 = transparente, 1 = branco, 2 = cor secundária).
class NewImageDialog : public QDialog
{
    Q_OBJECT
public:
    explicit NewImageDialog(QWidget *parent = nullptr);
    ~NewImageDialog() override;
    QSize imageSize() const;
    int background() const;
private:
    Ui::NewImageDialog *ui;
};

// "Redimensionar e inclinar" (como no Paint 7) ou, no modo Canvas, só o tamanho da tela.
class ResizeSkewDialog : public QDialog
{
    Q_OBJECT
public:
    enum class Mode { ResizeAndSkew, CanvasSize };
    ResizeSkewDialog(const QSize &baseSize, Mode mode, QWidget *parent = nullptr);
    ~ResizeSkewDialog() override;
    QSize newSize() const;
    double skewHorizontal() const;
    double skewVertical() const;
private:
    void syncFromPercent();
    void syncFromPixels();
    Ui::ResizeSkewDialog *ui;
    QSize m_base;
    bool m_busy = false;
};
