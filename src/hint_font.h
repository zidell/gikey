// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QFont>
#include <QFontDatabase>
#include <QtMath>

// Keep the Linux reference appearance on every platform. Qt scales these
// logical pixels for the display; point fonts additionally depend on OS DPI.
inline QFont hintFont(int size){
    static const QString family=[] {
        int id=QFontDatabase::addApplicationFont(":/gikey/fonts/NotoSans-Bold.ttf");
        if(id<0)qFatal("Cannot load bundled hint font");
        return QFontDatabase::applicationFontFamilies(id).first();
    }();
    QFont font(family);font.setWeight(QFont::Bold);
    font.setPixelSize(qRound(size*96.0/72.0));
    return font;
}
