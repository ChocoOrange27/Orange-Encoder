// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "encode.h"
#include <QProcess>
#include <QTemporaryDir>
#include <memory>

namespace oe {
// A single output owns one temporary directory and one process at a time.
class Runner final : public QObject {
    Q_OBJECT
public:
    explicit Runner(QObject *parent = nullptr);
    ~Runner() override;
    void start(const Media &media, const Options &options, const QString &folder);
    void cancel();
    bool busy() const { return active; }
    QString encoder() const { return current; }
    double encodedSeconds() const { return processed; }
    double speedFactor() const {
        if(checking||!speed.endsWith('x'))return 0;
        const double factor=speed.chopped(1).toDouble();
        return qIsFinite(factor)&&factor>0?factor:0;
    }
    QString diagnostics() const { return log; }
signals:
    // A negative percentage means the duration is unknown or has been exceeded.
    void progress(int percent, const QString &detail);
    void completed(bool ok, const QString &message, const QString &path);
private:
    void nextEncoder();
    void readProgress();
    void finished(int code, QProcess::ExitStatus status);
    void finish(bool ok, const QString &message, const QString &path = {});
    Media source;
    Options opts;
    QString directory, temporary, current, log, speed;
    std::unique_ptr<QTemporaryDir> scratch;
    QStringList remaining;
    QProcess process;
    QByteArray pending, errors;
    bool active = false, stopped = false, checking = false, retried = false;
    int percent = 0;
    double processed = 0;
};
} // namespace oe
