// SPDX-License-Identifier: GPL-2.0-or-later
#include "native.h"
#include "logging.h"
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusVariant>
#include <glib.h>
#include <atspi/atspi-version.h>
void prepareNativeApplication(){}
QJsonObject nativeDiagnostics(){
    QJsonObject result{{"accessibility",QString("AT-SPI %1.%2.%3").arg(ATSPI_MAJOR_VERSION).arg(ATSPI_MINOR_VERSION).arg(ATSPI_MICRO_VERSION)},{"trigger","double_ctrl"},{"session",qEnvironmentVariable("XDG_SESSION_TYPE")},{"desktop",qEnvironmentVariable("XDG_CURRENT_DESKTOP")}};
    QDBusInterface properties("org.a11y.Bus","/org/a11y/bus","org.freedesktop.DBus.Properties",QDBusConnection::sessionBus());
    QDBusReply<QDBusVariant> status=properties.call("Get",QString("org.a11y.Status"),QString("IsEnabled"));
    result["accessibilityBusAvailable"]=status.isValid();if(status.isValid())result["accessibilityEnabled"]=status.value().variant().toBool();else result["accessibilityBusError"]=status.error().message();return result;
}
void openNativePermissionSettings(const QString &kind){
    if(kind!="accessibility")return;
    QDBusInterface properties("org.a11y.Bus","/org/a11y/bus","org.freedesktop.DBus.Properties",QDBusConnection::sessionBus());
    auto reply=properties.call("Set",QString("org.a11y.Status"),QString("IsEnabled"),QVariant::fromValue(QDBusVariant(true)));
    require(reply.type()!=QDBusMessage::ErrorMessage,"AT-SPI 접근성을 활성화하지 못했습니다: "+reply.errorMessage());
    logEvent("accessibility.service_enabled",{{"service","AT-SPI"}});
}
