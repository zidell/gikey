// SPDX-License-Identifier: GPL-2.0-or-later
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <cstdio>
#include <stdexcept>
int main(int argc,char **argv){QCoreApplication app(argc,argv);QProcess process;try{
    if(argc!=2)throw std::runtime_error("worker executable argument missing");process.setProgram(QString::fromLocal8Bit(argv[1]));process.setArguments({"--worker"});process.start();if(!process.waitForStarted(5000))throw std::runtime_error("worker start failed");
    QByteArray buffer;auto read=[&]{QElapsedTimer timeout;timeout.start();while(!buffer.contains('\n')){if(timeout.elapsed()>10000)throw std::runtime_error("worker response timeout");process.waitForReadyRead(100);buffer+=process.readAllStandardOutput();if(process.state()==QProcess::NotRunning&&!buffer.contains('\n'))throw std::runtime_error(process.readAllStandardError().toStdString());}auto n=buffer.indexOf('\n');auto object=QJsonDocument::fromJson(buffer.left(n)).object();buffer.remove(0,n+1);return object;};
    if(!read()["ready"].toBool())throw std::runtime_error("worker not ready");process.write("{\"window\":{}}\n");process.closeWriteChannel();if(!read().contains("error"))throw std::runtime_error("invalid window request should fail without any input");if(!process.waitForFinished(5000)||process.exitCode()!=0)throw std::runtime_error("worker did not exit cleanly on EOF");puts("PASS: native worker startup, JSON request/error reply and clean EOF shutdown");return 0;
}catch(const std::exception &e){process.kill();process.waitForFinished();fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
