// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
bool startAtLoginEnabled();
void setStartAtLogin(bool enabled,const QString &configPath);
QString startAtLoginFile();
QString writableDefaultConfig(const QString &packagedDefault);
