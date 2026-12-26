// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QByteArray>
#include <QString>

namespace oe {
// Both the package SHA-256 and the detached RSA signature are raw bytes.
bool verifyUpdateSignature(const QString &fileName, const QByteArray &sha256, const QByteArray &signature);
} // namespace oe
