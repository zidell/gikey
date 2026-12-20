// SPDX-License-Identifier: GPL-3.0-only
#include <QCoreApplication>
#include <QLibrary>
#include <cstdio>
int main(int argc,char **argv){QCoreApplication app(argc,argv);
    if(argc!=2)return 1;QLibrary library(QString::fromLocal8Bit(argv[1]));
    library.setLoadHints(QLibrary::ResolveAllSymbolsHint);
    if(!library.load()){fprintf(stderr,"FAIL: KWin module load: %s\n",qPrintable(library.errorString()));return 1;}
    puts("PASS: KWin module loads with all symbols resolved outside the compositor");return 0;
}
