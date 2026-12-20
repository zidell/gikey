// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "core.h"
#include <QSet>
#include <cmath>

// Explicit coordinate selection, not inferred accessibility/button targets.
// The user chooses each region; no screenshot, OCR or application rule is used.
class CoordinateGrid {
    QVector<QRectF> history;
    QString alphabet;
public:
    void start(const QRectF &region,const QString &letters){
        require(!region.isEmpty()&&region.width()<=1e6&&region.height()<=1e6,"좌표 선택 영역 오류");
        for(auto n:{region.x(),region.y(),region.width(),region.height()})require(std::isfinite(n),"좌표 선택 영역 오류");
        QSet<QChar> unique;for(auto c:letters){require(c>='a'&&c<='z'&&!unique.contains(c),"좌표 선택 문자 오류");unique.insert(c);}
        require(letters.size()>=2,"좌표 선택 문자는 두 개 이상 필요합니다");
        alphabet=letters;history={region};
    }
    void clear(){history.clear();}
    bool active() const{return !history.isEmpty();}
    QRectF region() const{return active()?history.last():QRectF();}
    int depth() const{return history.size()-1;}
    // Click the center once the maximum error is eight logical pixels per axis.
    bool precise() const{
        constexpr double maxSide=16;
        return active()&&region().width()<=maxSide&&region().height()<=maxSide;
    }
    QVector<Target> cells() const{
        QVector<Target> result;if(!active())return result;
        int digits=1,capacity=alphabet.size();while(capacity<9){capacity*=alphabet.size();++digits;}
        auto r=region();
        for(int i=0;i<9;++i){
            Target t;t.id=QString("coordinate:%1:%2").arg(depth()).arg(i);t.kind="coordinate";t.role="manual grid region";
            t.box={r.left()+(i%3)*r.width()/3,r.top()+(i/3)*r.height()/3,r.width()/3,r.height()/3};
            t.code=QString(digits,alphabet[0]);int value=i;for(int j=digits-1;j>=0;--j){t.code[j]=alphabet[value%alphabet.size()];value/=alphabet.size();}
            result.append(t);
        }
        return result;
    }
    bool choose(const QString &code){
        if(!active()||history.size()>=20)return false;
        for(auto &t:cells())if(t.code==code){history.append(t.box);return true;}
        return false;
    }
    bool back(){if(history.size()<2)return false;history.removeLast();return true;}
};
