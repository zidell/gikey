// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QSet>
#include <QStringList>
struct HintShift {
    QSet<unsigned> keys;
    QStringList deferred;
    bool press(unsigned code,bool repeat=false){bool first=!keys.contains(code);keys.insert(code);return first&&!repeat;}
    void release(unsigned code){keys.remove(code);}
    bool held() const{return !keys.isEmpty();}
    QStringList take(){auto result=deferred;deferred.clear();return result;}
    void reset(){keys.clear();deferred.clear();}
};
