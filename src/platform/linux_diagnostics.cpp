// SPDX-License-Identifier: GPL-2.0-or-later
#include "native.h"
#include <glib.h>
#include <atspi/atspi-version.h>
void prepareNativeApplication(){}
QJsonObject nativeDiagnostics(){return {{"accessibility",QString("AT-SPI %1.%2.%3").arg(ATSPI_MAJOR_VERSION).arg(ATSPI_MINOR_VERSION).arg(ATSPI_MICRO_VERSION)},{"trigger","double_ctrl"},{"session",qEnvironmentVariable("XDG_SESSION_TYPE")},{"desktop",qEnvironmentVariable("XDG_CURRENT_DESKTOP")}};}

void openNativePermissionSettings(const QString &){}
