// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "core.h"
bool startAtLoginEnabled();
void setStartAtLogin(bool enabled,const QString &configPath);
QString startAtLoginFile();
QString writableDefaultConfig(const QString &packagedDefault);
