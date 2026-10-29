// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QDialog>
class QLineEdit;class QSpinBox;class QDoubleSpinBox;class QComboBox;class QCheckBox;
class SettingsDialog:public QDialog {
    QString path;
    Config original;
    QLineEdit *alphabet,*up,*down,*clickColor,*scrollColor,*webUp,*webDown,*webClose,*webBack,*webPrevTab,*webNextTab,*webReopen,*webReload;
    QComboBox *side,*trigger;
    QSpinBox *tap,*hold,*timeout,*steps,*font,*paddingX,*paddingY,*border;
    QDoubleSpinBox *opacity;
    QCheckBox *autostart,*webAuto;
    void save();
public:
    SettingsDialog(const QString &path,const Config &cfg,QWidget *parent=nullptr);
};
bool permissionsReady();
bool showPermissionGuide(QWidget *parent=nullptr);
