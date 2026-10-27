// SPDX-License-Identifier: GPL-2.0-or-later
#include "app.h"
#include "logging.h"
#include "desktop.h"
#include "settings.h"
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
#include "platform/native.h"
#include <QDir>
#include <QProcess>
#include <QFileInfo>
#include <QMessageBox>
#include <QStandardPaths>
#include "instance.h"
static void printJson(const QJsonObject &o){auto data=QJsonDocument(o).toJson();fwrite(data.constData(),1,data.size(),stdout);fflush(stdout);}
static void fixtureLog(const QJsonObject &o){QFile f(qEnvironmentVariable("GIKEY_FIXTURE_LOG",QDir::tempPath()+"/gikey-cpp-fixture.jsonl"));if(f.open(QIODevice::WriteOnly|QIODevice::Append))f.write(QJsonDocument(o).toJson(QJsonDocument::Compact)+'\n');}
static QWidget *fixture(){
    auto w=new QWidget;w->setWindowTitle("Gikey · C++ test fixture");w->resize(640,560);auto layout=new QVBoxLayout(w);
    layout->addWidget(new QLabel("Ctrl × 2 → yellow click / blue scroll · Esc cancel"));
    auto entry=new QLineEdit;entry->setPlaceholderText("Typing and Ctrl shortcuts should still work");layout->addWidget(entry);
    QObject::connect(entry,&QLineEdit::textChanged,[](const QString &s){fixtureLog({{"event","text"},{"value",s}});});
    auto button=new QPushButton("Test click");layout->addWidget(button);QObject::connect(button,&QPushButton::clicked,[]{fixtureLog({{"event","click"}});});
    auto tabs=new QTabWidget;tabs->setTabsClosable(true);tabs->addTab(new QLabel("Independent tab and close button"),"Example tab");layout->addWidget(tabs);
    auto scroll=new QScrollArea;auto content=new QWidget;auto rows=new QVBoxLayout(content);
    for(int i=1;i<=24;++i){auto b=new QPushButton(QString("Row %1").arg(i));rows->addWidget(b);QObject::connect(b,&QPushButton::clicked,[i]{fixtureLog({{"event","row"},{"row",i}});});}
    scroll->setWidget(content);scroll->setWidgetResizable(true);layout->addWidget(scroll);
    QObject::connect(scroll->verticalScrollBar(),&QScrollBar::valueChanged,[](int v){fixtureLog({{"event","scroll"},{"value",v}});});
    w->show();fixtureLog({{"event","ready"},{"pid",int(QCoreApplication::applicationPid())}});return w;
}
int main(int argc,char **argv){
    prepareNativeApplication();
    for(int i=1;i<argc;++i)if(QByteArray(argv[i])=="--worker")return workerMain(argc,argv);
    bool headless=false,preview=false,isFixture=false,isProbe=false;
    for(int i=1;i<argc;++i){QByteArray a(argv[i]);if(a=="--quit-running"||a=="--doctor"||a=="--check-config"||a=="--help"||a=="-h")headless=true;if(a=="--demo"||a=="--render-demo"||a=="--render-settings")preview=true;if(a=="--fixture")isFixture=true;if(a=="--probe")isProbe=true;}
    if(isFixture)qputenv("QT_LINUX_ACCESSIBILITY_ALWAYS_ON","1");
    std::unique_ptr<QCoreApplication> app;
    if(headless)app=std::make_unique<QCoreApplication>(argc,argv);else app=std::make_unique<QApplication>(argc,argv);
    app->setApplicationName("gikey");
    initializeLogging(headless?"command":isFixture?"fixture":preview?"preview":"app");
    QCommandLineParser args;args.setApplicationDescription("Gikey · C++ / Qt · Desktop keyboard hints");args.addHelpOption();
    QString defaultConfig=QStringLiteral(GIKEY_SOURCE_DIR)+"/config.toml";
    QString packaged=QCoreApplication::applicationDirPath()+"/config.toml";
#ifdef Q_OS_MACOS
    packaged=QCoreApplication::applicationDirPath()+"/../Resources/config.toml";
#endif
    if(QFileInfo::exists(packaged))defaultConfig=packaged;
    if(QFileInfo::exists(QDir::currentPath()+"/config.toml"))defaultConfig=QDir::currentPath()+"/config.toml";
    args.addOption({"config","TOML configuration","path",defaultConfig});
    for(auto name:{"doctor","probe","demo","fixture","check-config","replace","quit-running"})args.addOption({name,QString(name)+" mode"});
    args.addOption({"render-demo","Render a sample image without input hooks","path"});args.addOption({"render-settings","Render settings UI without input hooks","path"});args.addOption({"demo-prefix","Matched prefix for preview","text"});args.process(*app);
    try{
        if(args.isSet("quit-running")){SingleInstance stopper;stopper.acquire(true);return 0;}
        QString configPath=args.value("config");
        if(!args.isSet("config")&&(!QFileInfo::exists(QDir::currentPath()+"/config.toml")||QFileInfo(configPath).canonicalFilePath()==QFileInfo(packaged).canonicalFilePath()))configPath=writableDefaultConfig(defaultConfig);
        auto cfg=Config::load(configPath);
        logEvent("config.loaded",{{"path",configPath},{"trigger",cfg.triggerLabel},{"tap_ms",cfg.tapMs},{"hold_ms",cfg.holdMs},{"timeout_ms",cfg.timeoutMs}});
        if(args.isSet("check-config")){printJson({{"valid",true},{"alphabet",cfg.alphabet},{"trigger",cfg.triggerLabel=="Cmd"?"double_cmd":"double_ctrl"}});return 0;}
        if(args.isSet("doctor")){auto info=nativeDiagnostics();info["runtime"]="C++20 / Qt "+QString(qVersion());info["config"]=configPath;info["logs"]=logDirectory();printJson(info);return 0;}
        if(args.isSet("probe")){
            Backend backend(cfg,true);QProcess process;process.setProgram(QCoreApplication::applicationFilePath());process.setArguments({"--worker"});process.start();require(process.waitForStarted(3000),"작업 프로세스 시작 실패");
            QByteArray data;auto line=[&](){QElapsedTimer t;t.start();while(!data.contains('\n')){require(t.elapsed()<5000,"작업 프로세스 응답 시간 초과");process.waitForReadyRead(100);data+=process.readAllStandardOutput();if(process.state()==QProcess::NotRunning)throw std::runtime_error(process.readAllStandardError().toStdString());}auto n=data.indexOf('\n');auto value=QJsonDocument::fromJson(data.left(n)).object();data.remove(0,n+1);return value;};
            require(line()["ready"].toBool(),"작업 프로세스 초기화 실패");process.write(QJsonDocument(QJsonObject{{"request_id",QString("probe-%1").arg(QCoreApplication::applicationPid())},{"window",backend.snapshot()},{"budget_ms",cfg.timeoutMs}}).toJson(QJsonDocument::Compact)+'\n');auto result=line();printJson(result);process.closeWriteChannel();if(!process.waitForFinished(1000)){process.kill();process.waitForFinished();}return result.contains("error")?1:0;
        }
        auto qt=static_cast<QApplication*>(app.get());
        if(isFixture){auto window=fixture();QObject::connect(qt,&QApplication::aboutToQuit,window,&QWidget::deleteLater);return qt->exec();}
        qt->setQuitOnLastWindowClosed(false);qt->setDesktopFileName("org.gikey.App");
        if(args.isSet("render-settings")){SettingsDialog dialog(configPath,cfg);dialog.show();qt->processEvents();require(dialog.grab().save(args.value("render-settings")),"설정 이미지 저장 실패");return 0;}
        if(preview){
            Overlay overlay(qt->primaryScreen(),cfg,true);auto g=qt->primaryScreen()->geometry();
            Target a;a.id="a";a.role="button";a.name="Save";a.box=QRectF(g.x()+60,g.y()+80,110,36);a.code="qa";
            Target b;b.id="b";b.role="scroll pane";b.kind="scroll";b.box=QRectF(g.x()+60,g.y()+180,500,300);b.code="qw";
            overlay.display({a,b},args.value("demo-prefix"),"DEMO · Yellow: click / Blue: scroll");qt->processEvents();
            if(args.isSet("render-demo")){require(overlay.grab().save(args.value("render-demo")),"이미지 저장 실패");return 0;}
            QTimer::singleShot(15000,qt,&QApplication::quit);return qt->exec();
        }
        SingleInstance instance;require(instance.acquire(args.isSet("replace")),"Gikey가 이미 실행 중입니다. 트레이·메뉴바를 확인하세요.");
        if(startAtLoginEnabled())setStartAtLogin(true,configPath);
        App runtime(cfg,configPath);return qt->exec();
    }catch(const std::exception &e){logEvent("process.failure",{{"error",QString::fromUtf8(e.what())}},"error");fprintf(stderr,"Gikey: %s\n",e.what());
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
        if(!headless&&!preview&&!isFixture&&!isProbe)QMessageBox::critical(nullptr,"Gikey",QString::fromUtf8(e.what()));
#endif
        return 1;}
}
