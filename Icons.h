#pragma once

#include "PaintCanvas.h"

#include <QIcon>

// Ícones coloridos desenhados por código (sem arquivos de imagem), no estilo do Paint do Windows 7.
namespace Icons {

enum class Action {
    Paste, Cut, Copy, Crop, Resize, Rotate, Select, Undo, Redo, Save, New, Open,
    ZoomIn, ZoomOut, ZoomActual, ZoomFit, Grid, FullScreen, StatusBar, EditColors,
    Outline, Fill, Size, Brushes, Shapes,
    FilterColor, FilterBlur, FilterEffect, FilterShadow, App
};

QIcon tool(PaintCanvas::Tool t, int size = 32);
QIcon action(Action a, int size = 32);
QIcon filter(PaintCanvas::Filter f, int size = 16);
QIcon sizeLine(int thickness, int w = 64, int h = 16);     // amostra de espessura para o menu "Tamanho"
QIcon colorSwatch(const QColor &c, int size = 32);          // botões Cor 1 / Cor 2

} // namespace Icons
