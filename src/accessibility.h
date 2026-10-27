// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <memory>
class Accessibility {
    struct Private;
    std::unique_ptr<Private> d;
public:
    Accessibility();
    ~Accessibility();
    QJsonObject request(const QJsonObject &request);
};
int workerMain(int argc,char **argv);
