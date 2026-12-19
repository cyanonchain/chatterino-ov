// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <stdexcept>
#include <string>

class QProcess;

namespace chatterino {

class Exception : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

#ifdef Q_OS_WIN
constexpr inline QStringView STREAMLINK_BINARY_NAME = u"streamlink.exe";
#else
constexpr inline QStringView STREAMLINK_BINARY_NAME = u"streamlink";
#endif

struct StreamlinkQualitySelection {
    QString quality = QStringLiteral("best");
    QStringList extraArguments;
};

StreamlinkQualitySelection streamlinkQualityForPreview();

void openStreamlink(const QString &channelURL, const QString &quality,
                    QStringList extraArguments = QStringList());

void openStreamlinkForChannel(const QString &channel,
                              QStringView prefixURL = u"twitch.tv/");

/**
 * Resolve a playable stream URL via `streamlink --stream-url`.
 * Honors the custom path, preferred quality, and Additional options
 * (including --twitch-proxy-playlist for streamlink-ttvlol).
 */
void resolveStreamlinkStreamUrl(
    const QString &channelLogin,
    const std::function<void(QString streamUrl, QString error)> &callback);

/**
 * Start Streamlink's continuous local HTTP player for a Twitch channel.
 * On success, `callback` receives an owned QProcess that must be killed by the
 * caller, plus a localhost URL such as http://127.0.0.1:PORT/.
 */
void startStreamlinkHttpPreview(
    const QString &channelLogin,
    const std::function<void(QProcess *process, QString localUrl, QString error)>
        &callback);

}  // namespace chatterino
