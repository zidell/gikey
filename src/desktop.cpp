// SPDX-License-Identifier: GPL-2.0-or-later
#include "desktop.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QXmlStreamWriter>
QString startAtLoginFile(){
#ifdef Q_OS_WIN
    return "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
#elif defined(Q_OS_MACOS)
    return QDir::homePath()+"/Library/LaunchAgents/org.gikey.login.plist";
#else
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/autostart/org.gikey.desktop";
#endif
}
bool startAtLoginEnabled(){
#ifdef Q_OS_WIN
    QSettings registry(startAtLoginFile(),QSettings::NativeFormat);return registry.contains("Gikey");
#else
    return QFileInfo::exists(startAtLoginFile());
#endif
}
void setStartAtLogin(bool enabled,const QString &configPath){
    auto exe=QDir::toNativeSeparators(QCoreApplication::applicationFilePath());auto config=QDir::toNativeSeparators(QFileInfo(configPath).absoluteFilePath());
#ifdef Q_OS_WIN
    // Windows filenames cannot contain a quote; still reject it explicitly in
    // case this function is ever fed an arbitrary command rather than a path.
    require(!exe.contains('"')&&!config.contains('"'),"자동 실행 경로에 잘못된 따옴표가 있습니다");
    QSettings registry(startAtLoginFile(),QSettings::NativeFormat);if(enabled)registry.setValue("Gikey",'"'+exe+"\" --config \""+config+'"');else registry.remove("Gikey");registry.sync();require(registry.status()==QSettings::NoError,"Windows 자동 실행 설정 저장 실패");
#else
    QString path=startAtLoginFile();
    if(!enabled){if(QFileInfo::exists(path))require(QFile::remove(path),"자동 실행 등록 해제 실패");return;}
    require(QDir().mkpath(QFileInfo(path).absolutePath()),"자동 실행 폴더 생성 실패");QSaveFile output(path);require(output.open(QIODevice::WriteOnly),"자동 실행 설정 파일 열기 실패");
#ifdef Q_OS_MACOS
    // User-owned login agent: no daemon, KeepAlive, shell, or elevation. The
    // config argument is preserved even for explicitly selected config files.
    QXmlStreamWriter xml(&output);xml.setAutoFormatting(true);xml.writeStartDocument();xml.writeDTD("<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">");xml.writeStartElement("plist");xml.writeAttribute("version","1.0");xml.writeStartElement("dict");
    xml.writeTextElement("key","Label");xml.writeTextElement("string","org.gikey.login");xml.writeTextElement("key","ProgramArguments");xml.writeStartElement("array");for(auto s:{exe,QString("--config"),config})xml.writeTextElement("string",s);xml.writeEndElement();xml.writeTextElement("key","RunAtLoad");xml.writeEmptyElement("true");xml.writeTextElement("key","LimitLoadToSessionType");xml.writeTextElement("string","Aqua");xml.writeTextElement("key","AssociatedBundleIdentifiers");xml.writeStartElement("array");xml.writeTextElement("string","org.gikey.App");xml.writeEndElement();xml.writeEndElement();xml.writeEndElement();xml.writeEndDocument();require(!xml.hasError(),"로그인 에이전트 설정 작성 실패");
#else
    auto quote=[](QString text){text.replace('\\',"\\\\");text.replace('"',"\\\"");text.replace('`',"\\`");text.replace('$',"\\$");text.replace('%',"%%");return '"'+text+'"';};
    auto text="[Desktop Entry]\nType=Application\nName=Gikey\nComment=Desktop keyboard hints\nExec="+quote(exe)+" --config "+quote(config)+"\nTerminal=false\nX-GNOME-Autostart-enabled=true\n";auto bytes=text.toUtf8();require(output.write(bytes)==bytes.size(),"자동 실행 설정 작성 실패");
#endif
    require(output.commit(),"자동 실행 설정 저장 실패");
#endif
}
QString writableDefaultConfig(const QString &packagedDefault){
    auto path=QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)+"/config.toml";
    if(!QFileInfo::exists(path)){
        require(QDir().mkpath(QFileInfo(path).absolutePath()),"설정 폴더 생성 실패");require(QFile::copy(packagedDefault,path),"기본 설정 복사 실패");QFile::setPermissions(path,QFile::ReadOwner|QFile::WriteOwner);
    }
    return path;
}
