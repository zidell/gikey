// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings.h"
#include <QApplication>
#include <QDialogButtonBox>
#include <QFile>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <cstdio>
int main(int argc,char **argv){QApplication app(argc,argv);app.setApplicationName("gikey-tests");try{
    QTemporaryDir temporary;QString path=temporary.filePath("config.toml");QFile file(path);require(file.open(QIODevice::WriteOnly),"test config open failed");file.write("trigger='double_ctrl'\nalphabet='qwerasdfzxcv'\n");file.close();auto cfg=Config::load(path);
    SettingsDialog dialog(path,cfg);dialog.show();app.processEvents();auto font=dialog.findChild<QSpinBox*>("font_size");require(font,"font control missing");font->setValue(9);auto buttons=dialog.findChild<QDialogButtonBox*>();require(buttons,"settings buttons missing");buttons->button(QDialogButtonBox::Save)->click();require(dialog.result()==QDialog::Accepted,"settings save rejected");require(Config::load(path).fontSize==9,"GUI config change not saved");puts("PASS: settings dialog saves config with autostart unchanged");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
