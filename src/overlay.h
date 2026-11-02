// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QWidget>
#include <QScreen>
#include <QPointer>
#include <optional>
#include <memory>
class Overlay:public QWidget {
    // Qt deletes a QScreen when its display disconnects, e.g. across sleep.
    QPointer<QScreen> screen;
    Config cfg;
    QVector<Target> targets;
    QString prefix,status;
    std::optional<Target> selected;
    bool demo=false,newTab=false;
    std::optional<QRectF> coordinateRegion;
    struct LabelLayout;
    std::unique_ptr<LabelLayout> layout;
    bool layoutDirty=true;
    void rebuildLabels();
protected:
    void paintEvent(QPaintEvent *) override;
public:
    Overlay(QScreen *screen,const Config &config,bool preview=false);
    ~Overlay() override;
    void display(const QVector<Target> &items,const QString &prefix,const QString &status,const std::optional<Target> &selected={},bool newTab=false);
    void clear();
    void displayCoordinates(const QRectF &region,const QVector<Target> &cells,const QString &prefix,const QString &status);
};
