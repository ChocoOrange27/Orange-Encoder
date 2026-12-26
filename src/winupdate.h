// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QByteArray>
#include <QString>
#include <QUrl>

namespace oe {
bool isWindowsInstallation();
QString markWindowsDownload(const QString &path, const QUrl &url);
// Pass the raw SHA-256 authenticated by the release signature. The caller
// keeps the temporary setup directory alive after a successful launch.
QString installWindowsUpdate(const QString &path, const QByteArray &sha256);
} // namespace oe
