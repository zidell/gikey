// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings.h"
#include "desktop.h"
#include "platform/native.h"
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
SettingsDialog::SettingsDialog(const QString &file,const Config &cfg,QWidget *parent):QDialog(parent),path(file),original(cfg){
    setWindowTitle("Gikey 설정");resize(480,480);auto layout=new QVBoxLayout(this);auto tabs=new QTabWidget;layout->addWidget(tabs);
    auto form=[&](const QString &name){auto page=new QWidget;auto f=new QFormLayout(page);tabs->addTab(page,name);return f;};
    auto integer=[](int value,int low,int high){auto w=new QSpinBox;w->setRange(low,high);w->setValue(value);return w;};
    auto keys=form("키·타이밍");trigger=new QComboBox;trigger->setObjectName("trigger_mode");
#ifdef Q_OS_MACOS
    trigger->addItem("Cmd 두 번 탭","double_cmd");
#else
    trigger->addItem("Ctrl 두 번 탭","double_ctrl");
#endif
    trigger->addItem("Ctrl+Shift 눌렀다 떼기","ctrl_shift");trigger->addItem("Caps Lock+Ctrl 눌렀다 떼기","ctrl_capslock");trigger->setCurrentIndex(trigger->findData(cfg.trigger));keys->addRow("트리거",trigger);alphabet=new QLineEdit(cfg.alphabet);keys->addRow("후보 문자",alphabet);
    side=new QComboBox;side->addItem("양쪽 허용 (두 번 탭은 같은 쪽)","either");side->addItem("왼쪽만","left");side->addItem("오른쪽만","right");side->setCurrentIndex(side->findData(cfg.side));keys->addRow("트리거 키 위치",side);
    tap=integer(cfg.tapMs,100,1000);tap->setSuffix(" ms");hold=integer(cfg.holdMs,50,1000);hold->setSuffix(" ms");timeout=integer(cfg.timeoutMs,100,10000);timeout->setSuffix(" ms");keys->addRow("두 탭 사이 최대 간격",tap);keys->addRow("한 번 누름 최대 시간",hold);keys->addRow("인식 제한 시간",timeout);
    auto updateTrigger=[this]{bool doubleTap=trigger->currentData().toString().startsWith("double_");tap->setEnabled(doubleTap);hold->setEnabled(doubleTap);};
    connect(trigger,&QComboBox::currentIndexChanged,this,updateTrigger);updateTrigger();
    auto triggerNote=new QLabel("조합 트리거는 누르는 순서와 관계없이 두 키를 모두 떼면 실행합니다. 다른 키가 섞이면 실행하지 않습니다. Caps Lock의 기본 잠금 전환은 유지됩니다.");triggerNote->setWordWrap(true);keys->addRow(triggerNote);
    auto scrolling=form("스크롤");up=new QLineEdit(cfg.up);down=new QLineEdit(cfg.down);up->setMaxLength(1);down->setMaxLength(1);steps=integer(cfg.steps,1,20);scrolling->addRow("위로",up);scrolling->addRow("아래로",down);scrolling->addRow("한 번에 이동할 양",steps);auto note=new QLabel("스크롤 영역을 선택한 뒤에만 이 키를 사용합니다.");note->setWordWrap(true);scrolling->addRow(note);
    auto web=form("웹");webAuto=new QCheckBox("웹 페이지에서 자동 탐색 모드 사용");webAuto->setObjectName("web_auto_navigation");webAuto->setChecked(cfg.webAuto);web->addRow(webAuto);
    auto webKey=[&](const QString &label,const QString &value,const QString &name){auto edit=new QLineEdit(value);edit->setMaxLength(1);edit->setObjectName(name);web->addRow(label,edit);return edit;};
    webUp=webKey("위로",cfg.webUp,"web_up");webDown=webKey("아래로",cfg.webDown,"web_down");webClose=webKey("탭 닫기",cfg.webClose,"web_close");webBack=webKey("뒤로 가기",cfg.webBack,"web_back");
    webPrevTab=webKey("이전 탭",cfg.webPrevTab,"web_prev_tab");webNextTab=webKey("다음 탭",cfg.webNextTab,"web_next_tab");webReopen=webKey("닫은 탭 다시 열기",cfg.webReopen,"web_reopen_tab");webReload=webKey("새로고침",cfg.webReload,"web_reload");
    auto webNote=new QLabel("웹 단축키는 중복 없는 영문자 한 글자씩 지정하세요. 스크롤 키는 누르는 동안 반복합니다. 입력칸·주소창에서는 타이핑을 유지합니다. 현재 자동 모드는 Linux Chrome/Chromium에서 지원하며, 판별이 불확실하면 해제합니다.");webNote->setWordWrap(true);web->addRow(webNote);
    auto appearance=form("모양");font=integer(cfg.fontSize,6,40);font->setObjectName("font_size");font->setToolTip("모든 운영체제에서 같은 크기로 표시합니다. 화면 배율은 적용됩니다.");paddingX=integer(cfg.paddingX,0,30);paddingY=integer(cfg.paddingY,0,30);border=integer(cfg.borderWidth,1,10);opacity=new QDoubleSpinBox;opacity->setRange(0,1);opacity->setSingleStep(.05);opacity->setValue(cfg.matchedOpacity);appearance->addRow("힌트 글자 크기",font);appearance->addRow("좌우 여백",paddingX);appearance->addRow("상하 여백",paddingY);appearance->addRow("입력한 문자의 불투명도",opacity);appearance->addRow("스크롤 테두리 두께",border);
    auto color=[&](const QString &label,const QColor &value){auto row=new QWidget;auto h=new QHBoxLayout(row);h->setContentsMargins(0,0,0,0);auto edit=new QLineEdit(value.name(QColor::HexArgb));auto choose=new QPushButton("선택…");h->addWidget(edit);h->addWidget(choose);connect(choose,&QPushButton::clicked,this,[this,edit]{auto c=QColorDialog::getColor(QColor(edit->text()),this,"힌트 색상",QColorDialog::ShowAlphaChannel);if(c.isValid())edit->setText(c.name(QColor::HexArgb));});appearance->addRow(label,row);return edit;};
    clickColor=color("클릭 힌트",cfg.clickColor);scrollColor=color("스크롤 힌트·테두리",cfg.scrollColor);
    autostart=new QCheckBox("로그인 시 자동 실행");autostart->setChecked(startAtLoginEnabled());layout->addWidget(autostart);
    auto location=new QLabel("설정 파일: "+path);location->setWordWrap(true);location->setTextInteractionFlags(Qt::TextSelectableByMouse);layout->addWidget(location);
    // Qt 표준 버튼은 번역 파일 없이 영어로 나오므로 글자를 직접 지정한다. 순서는 OS 관례를 따른다.
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);buttons->button(QDialogButtonBox::Save)->setText("저장");buttons->button(QDialogButtonBox::Cancel)->setText("취소");connect(buttons,&QDialogButtonBox::accepted,this,&SettingsDialog::save);connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);layout->addWidget(buttons);
}
void SettingsDialog::save(){
    auto c=original;c.trigger=trigger->currentData().toString();c.webAuto=webAuto->isChecked();c.webUp=webUp->text().trimmed().toLower();c.webDown=webDown->text().trimmed().toLower();c.webClose=webClose->text().trimmed().toLower();c.webBack=webBack->text().trimmed().toLower();c.webPrevTab=webPrevTab->text().trimmed().toLower();c.webNextTab=webNextTab->text().trimmed().toLower();c.webReopen=webReopen->text().trimmed().toLower();c.webReload=webReload->text().trimmed().toLower();c.alphabet=alphabet->text().trimmed().toLower();c.side=side->currentData().toString();c.up=up->text().toLower();c.down=down->text().toLower();c.tapMs=tap->value();c.holdMs=hold->value();c.timeoutMs=timeout->value();c.steps=steps->value();c.fontSize=font->value();c.paddingX=paddingX->value();c.paddingY=paddingY->value();c.borderWidth=border->value();c.matchedOpacity=opacity->value();c.clickColor=QColor(clickColor->text());c.scrollColor=QColor(scrollColor->text());
    bool oldStartup=startAtLoginEnabled(),changed=autostart->isChecked()!=oldStartup;
    try{require(c.clickColor.isValid()&&c.scrollColor.isValid(),"올바른 색상을 입력하세요");if(changed)setStartAtLogin(autostart->isChecked(),path);try{saveConfig(path,c);}catch(...){if(changed)setStartAtLogin(oldStartup,path);throw;}accept();}
    catch(const std::exception &e){QMessageBox::warning(this,"설정을 저장하지 못했습니다",QString::fromUtf8(e.what()));}
}
bool permissionsReady(){auto info=nativeDiagnostics();return !info["permissionRequired"].toBool();}
bool showPermissionGuide(QWidget *parent){
    QDialog dialog(parent);dialog.setWindowTitle("Gikey 권한 확인");dialog.resize(450,260);auto layout=new QVBoxLayout(&dialog);auto status=new QLabel;status->setWordWrap(true);layout->addWidget(status);
#ifdef Q_OS_MACOS
    layout->addWidget(new QLabel("입력 감지·차단과 클릭을 위해 아래 권한이 필요합니다."));
    auto accessibilityButton=new QPushButton("손쉬운 사용 설정 열기");layout->addWidget(accessibilityButton);QObject::connect(accessibilityButton,&QPushButton::clicked,&dialog,[]{openNativePermissionSettings("accessibility");});
    auto inputButton=new QPushButton("입력 모니터링 설정 열기");layout->addWidget(inputButton);QObject::connect(inputButton,&QPushButton::clicked,&dialog,[]{openNativePermissionSettings("input");});
    auto screen=new QPushButton("화면 기록 설정 열기 (선택: Zellij 패널 인식)");layout->addWidget(screen);
    QObject::connect(screen,&QPushButton::clicked,&dialog,[]{openNativePermissionSettings("screen");});
#else
    auto note=new QLabel(
#ifdef Q_OS_WIN
        "일반 창에는 별도 권한 승인 창이 없습니다. 관리자 권한으로 실행한 앱은 Gikey도 같은 권한으로 실행해야 조작할 수 있습니다. UAC 보안 화면은 조작하지 않습니다."
#else
        "현재 KDE Wayland 구현은 AT-SPI와 KWin 세션 어댑터를 사용합니다. 별도 화면 녹화·관리자 승인 창은 필요하지 않습니다. 필요한 시스템 패키지는 README를 확인하세요."
#endif
    );note->setWordWrap(true);layout->addWidget(note);
#endif
    auto buttons=new QDialogButtonBox;auto refresh=buttons->addButton("다시 확인",QDialogButtonBox::ActionRole);auto close=buttons->addButton("닫기",QDialogButtonBox::RejectRole);layout->addWidget(buttons);
    auto update=[&]{auto info=nativeDiagnostics();
#ifdef Q_OS_MACOS
        bool accessibility=info["accessibilityTrusted"].toBool(),input=info["inputMonitoringGranted"].toBool();
        inputButton->setVisible(accessibility&&!input);
        QString inputStatus=input?(accessibility?"사용 가능 (손쉬운 사용 권한 포함)":"허용됨"):(accessibility?"추가 승인 필요":"손쉬운 사용 승인 후 확인");
        status->setText(QString("손쉬운 사용: %1\n입력 접근: %2\n화면 기록 (Zellij 패널, 선택): %3\n승인 후에도 반영되지 않으면 Gikey를 다시 실행하세요.").arg(accessibility?"허용됨":"승인 필요",inputStatus,info["terminalScreenCaptureGranted"].toBool()?"허용됨":"허용되지 않음"));
#else
        status->setText("인식 방식: "+info["accessibility"].toString());
#endif
        if(permissionsReady())refresh->setText("확인");
    };
    QObject::connect(refresh,&QPushButton::clicked,&dialog,[&]{update();if(permissionsReady())dialog.accept();});QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::reject);QTimer timer;QObject::connect(&timer,&QTimer::timeout,&dialog,update);timer.start(1500);update();dialog.exec();return permissionsReady();
}
