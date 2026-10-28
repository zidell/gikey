// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QWidget>
#include <QScreen>
#include <optional>
class Overlay:public QWidget {
    QScreen *screen;
    Config cfg;
    QVector<Target> targets;
    QString prefix,status;
    std::optional<Target> selected;
    bool demo=false,newTab=false;
protected:
    void paintEvent(QPaintEvent *) override;
public:
    Overlay(QScreen *screen,const Config &config,bool preview=false);
    void display(const QVector<Target> &items,const QString &prefix,const QString &status,const std::optional<Target> &selected={},bool newTab=false);
    void clear();
};
