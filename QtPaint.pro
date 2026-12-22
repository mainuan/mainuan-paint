QT       += widgets
CONFIG   += c++17
TEMPLATE  = app
TARGET    = QtPaint

# O widget de desenho (PaintCanvas) é independente da interface de demonstração.
include(PaintCanvas.pri)

# Demo: interface construída com arquivos .ui (Qt Designer) e estilo inspirado no Paint do Windows 7.
HEADERS  += MainWindow.h Icons.h Dialogs.h
SOURCES  += main.cpp MainWindow.cpp Icons.cpp Dialogs.cpp
FORMS    += MainWindow.ui NewImageDialog.ui ResizeSkewDialog.ui
RESOURCES += resources.qrc
