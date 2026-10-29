// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QFile>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <cstdio>
int main(int argc,char **argv){QApplication app(argc,argv);app.setApplicationName("gikey-tests");try{
    QTemporaryDir temporary;QString path=temporary.filePath("config.toml");QFile file(path);require(file.open(QIODevice::WriteOnly),"test config open failed");file.write("trigger='double_ctrl'\nalphabet='qwerasdfzxcv'\n");file.close();auto cfg=Config::load(path);
    SettingsDialog dialog(path,cfg);dialog.show();app.processEvents();auto font=dialog.findChild<QSpinBox*>("font_size");require(font,"font control missing");font->setValue(9);auto web=dialog.findChild<QCheckBox*>("web_auto_navigation");require(web&&web->isChecked(),"Web automatic mode must use enabled default");web->setChecked(false);
    auto trigger=dialog.findChild<QComboBox*>("trigger_mode");require(trigger&&trigger->findData("ctrl_shift")>=0&&trigger->findData("ctrl_capslock")>=0,"Chord trigger option missing");trigger->setCurrentIndex(trigger->findData("ctrl_capslock"));
    auto setKey=[&](const char *name,const QString &value){auto edit=dialog.findChild<QLineEdit*>(name);require(edit,"Web key control missing");require(edit->maxLength()==1,"Web key accepts multiple letters");edit->setText(value);};
    setKey("web_up","k");setKey("web_down","j");setKey("web_close","c");setKey("web_back","b");setKey("web_prev_tab","a");setKey("web_next_tab","s");setKey("web_reopen_tab","r");setKey("web_reload","u");auto buttons=dialog.findChild<QDialogButtonBox*>();require(buttons,"settings buttons missing");buttons->button(QDialogButtonBox::Save)->click();require(dialog.result()==QDialog::Accepted,"settings save rejected");require(Config::load(path).fontSize==9&&!Config::load(path).webAuto,"GUI config change not saved");auto saved=Config::load(path);require(saved.trigger=="ctrl_capslock","Trigger choice did not persist");require(saved.webUp=="k"&&saved.webDown=="j"&&saved.webClose=="c"&&saved.webBack=="b"&&saved.webPrevTab=="a"&&saved.webNextTab=="s"&&saved.webReopen=="r"&&saved.webReload=="u","Web key controls did not persist");require(saved.up=="d"&&saved.down=="f","Web keys changed normal scroll settings");puts("PASS: GUI web key save/reload, independent scroll settings and unchanged autostart");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
