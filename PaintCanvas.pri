# Inclua em qualquer projeto qmake:   include(PaintCanvas.pri)
# Fornece apenas o PaintCanvas (superfície de desenho); a interface fica por sua conta.
QT += widgets

HEADERS += $$PWD/PaintCanvas.h

SOURCES += \
    $$PWD/PaintCanvas.cpp \
    $$PWD/PaintCanvasTools.cpp \
    $$PWD/PaintCanvasInput.cpp \
    $$PWD/PaintCanvasShapes.cpp \
    $$PWD/PaintCanvasSelection.cpp \
    $$PWD/PaintCanvasFilters.cpp

INCLUDEPATH += $$PWD
