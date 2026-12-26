// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QString>
#include <QTemporaryDir>

namespace oe {
QString markMacDownload(const QString &path);
QString macUpdateStageTemplate();
// The caller authenticates the download and owns the staging directory until
// installation finishes. Mounting, copying and validation run off the UI thread.
QString stageMacUpdate(const QString &imagePath, const QString &version, QTemporaryDir &stage);
QString installMacUpdate(QTemporaryDir &stage);

namespace detail {
// Keep the atomic replacement testable with two disposable bundles.
QString exchangeMacUpdate(const QString &installed, QTemporaryDir &stage,
                          bool (*scheduleRestart)(const QString &));
}
}
