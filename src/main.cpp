// SPDX-License-Identifier: GPL-2.0-or-later
#include "app.h"
#include "accessibility.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <cstdio>
#include <unistd.h>
#include <glib.h>
#include <atspi/atspi-version.h>
static void printJson(const QJsonObject &o){auto data=QJsonDocument(o).toJson();fwrite(data.constData(),1,data.size(),stdout);fflush(stdout);}
static void fixtureLog(const QJsonObject &o){QFile f(qEnvironmentVariable("KEY_HITS_FIXTURE_LOG","/tmp/key-hits-cpp-fixture.jsonl"));if(f.open(QIODevice::WriteOnly|QIODevice::Append))f.write(QJsonDocument(o).toJson(QJsonDocument::Compact)+'\n');}
static QWidget *fixture(){
    auto w=new QWidget;w->setWindowTitle("Key Hits · C++ test fixture");w->resize(640,560);auto layout=new QVBoxLayout(w);
    layout->addWidget(new QLabel("Ctrl × 2 → yellow click / blue scroll · Esc cancel"));
    auto entry=new QLineEdit;entry->setPlaceholderText("Typing and Ctrl shortcuts should still work");layout->addWidget(entry);
    QObject::connect(entry,&QLineEdit::textChanged,[](const QString &s){fixtureLog({{"event","text"},{"value",s}});});
    auto button=new QPushButton("Test click");layout->addWidget(button);QObject::connect(button,&QPushButton::clicked,[]{fixtureLog({{"event","click"}});});
    auto tabs=new QTabWidget;tabs->setTabsClosable(true);tabs->addTab(new QLabel("Independent tab and close button"),"Example tab");layout->addWidget(tabs);
    auto scroll=new QScrollArea;auto content=new QWidget;auto rows=new QVBoxLayout(content);
    for(int i=1;i<=24;++i){auto b=new QPushButton(QString("Row %1").arg(i));rows->addWidget(b);QObject::connect(b,&QPushButton::clicked,[i]{fixtureLog({{"event","row"},{"row",i}});});}
    scroll->setWidget(content);scroll->setWidgetResizable(true);layout->addWidget(scroll);
    QObject::connect(scroll->verticalScrollBar(),&QScrollBar::valueChanged,[](int v){fixtureLog({{"event","scroll"},{"value",v}});});
    w->show();fixtureLog({{"event","ready"},{"pid",int(getpid())}});return w;
}
int main(int argc,char **argv){
    for(int i=1;i<argc;++i)if(QByteArray(argv[i])=="--worker")return workerMain(argc,argv);
    bool headless=false,preview=false,isFixture=false;
    for(int i=1;i<argc;++i){QByteArray a(argv[i]);if(a=="--probe"||a=="--doctor"||a=="--check-config")headless=true;if(a=="--demo"||a=="--render-demo")preview=true;if(a=="--fixture")isFixture=true;}
    if(isFixture)qputenv("QT_LINUX_ACCESSIBILITY_ALWAYS_ON","1");
    if(!preview&&!isFixture&&!headless)qputenv("QT_WAYLAND_SHELL_INTEGRATION","layer-shell");
    std::unique_ptr<QCoreApplication> app;
    if(headless)app=std::make_unique<QCoreApplication>(argc,argv);else app=std::make_unique<QApplication>(argc,argv);
    app->setApplicationName("key-hits");
    QCommandLineParser args;args.setApplicationDescription("Key Hits · C++ / Qt · KDE Wayland");args.addHelpOption();
    args.addOption({"config","TOML configuration","path",QStringLiteral(KEY_SOURCE_DIR)+"/config.toml"});
    for(auto name:{"doctor","probe","demo","fixture","check-config"})args.addOption({name,QString(name)+" mode"});
    args.addOption({"render-demo","Render a sample image without input hooks","path"});args.addOption({"demo-prefix","Matched prefix for preview","text"});args.process(*app);
    try{
        auto cfg=Config::load(args.value("config"));
        if(args.isSet("check-config")){printJson({{"valid",true},{"alphabet",cfg.alphabet},{"trigger","double_ctrl"}});return 0;}
        if(args.isSet("doctor")){printJson({{"runtime","C++20 / Qt "+QString(qVersion())},{"session",qEnvironmentVariable("XDG_SESSION_TYPE")},{"desktop",qEnvironmentVariable("XDG_CURRENT_DESKTOP")},{"atspi",QString("%1.%2.%3").arg(ATSPI_MAJOR_VERSION).arg(ATSPI_MINOR_VERSION).arg(ATSPI_MICRO_VERSION)},{"config",args.value("config")}});return 0;}
        if(args.isSet("probe")){Backend backend(cfg,true);Accessibility reader;auto result=reader.request({{"window",backend.snapshot()},{"budget_ms",cfg.timeoutMs}});printJson(result);return result.contains("error")?1:0;}
        auto qt=static_cast<QApplication*>(app.get());
        if(isFixture){auto window=fixture();QObject::connect(qt,&QApplication::aboutToQuit,window,&QWidget::deleteLater);return qt->exec();}
        qt->setQuitOnLastWindowClosed(false);qt->setDesktopFileName("org.keyhits.App");
        if(preview){
            Overlay overlay(qt->primaryScreen(),cfg,true);auto g=qt->primaryScreen()->geometry();
            Target a;a.id="a";a.role="button";a.name="Save";a.box=QRectF(g.x()+60,g.y()+80,110,36);a.code="qa";
            Target b;b.id="b";b.role="scroll pane";b.kind="scroll";b.box=QRectF(g.x()+60,g.y()+180,500,300);b.code="qw";
            overlay.display({a,b},args.value("demo-prefix"),"DEMO · Yellow: click / Blue: scroll");qt->processEvents();
            if(args.isSet("render-demo")){require(overlay.grab().save(args.value("render-demo")),"이미지 저장 실패");return 0;}
            QTimer::singleShot(15000,qt,&QApplication::quit);return qt->exec();
        }
        App runtime(cfg);return qt->exec();
    }catch(const std::exception &e){fprintf(stderr,"Key Hits: %s\n",e.what());return 1;}
}
