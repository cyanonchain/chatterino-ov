// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "util/StreamLink.hpp"

#include "Application.hpp"
#include "common/LinkParser.hpp"
#include "common/QLogging.hpp"
#include "common/Version.hpp"
#include "singletons/Settings.hpp"
#include "singletons/WindowManager.hpp"
#include "widgets/dialogs/QualityPopup.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/Window.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QErrorMessage>
#include <QFileInfo>
#include <QHostAddress>
#include <QPointer>
#include <QProcess>
#include <QStringBuilder>
#include <QTcpServer>
#include <QTimer>

#include <functional>
#include <memory>
#include <utility>

namespace {

using namespace chatterino;

// Previous built-in list. Existing installs still have this saved.
constexpr QStringView LEGACY_STREAMLINK_OPTS =
    u"--twitch-proxy-playlist="
    "httpproxy://firefox.api.cdn-perfprod.com:2023,"
    "httpproxy://chromium.api.cdn-perfprod.com:2023,"
    "https://lb-eu.cdn-perfprod.com,"
    "https://lb-na.cdn-perfprod.com "
    "--twitch-proxy-playlist-fallback";

// TTV LOL PRO public proxies: v2 HTTP proxies first, then the v1 playlist
// proxies published for desktop use.
constexpr QStringView DEFAULT_STREAMLINK_OPTS =
    u"--twitch-proxy-playlist="
    "httpproxy://firefox.api.cdn-perfprod.com:2023,"
    "httpproxy://chromium.api.cdn-perfprod.com:2023,"
    "https://lb-na.cdn-perfprod.com,"
    "https://lb-eu.cdn-perfprod.com,"
    "https://lb-eu2.cdn-perfprod.com,"
    "https://lb-eu4.cdn-perfprod.com,"
    "https://lb-eu5.cdn-perfprod.com,"
    "https://lb-as.cdn-perfprod.com,"
    "https://lb-sa.cdn-perfprod.com,"
    "https://as.luminous.dev "
    "--twitch-proxy-playlist-fallback";

QString supportPath(const QString &relative)
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(relative);
}

QString bundledStreamlinkExecutable()
{
    const auto primary = supportPath(QStringLiteral("support/streamlink/bin/") +
                                     STREAMLINK_BINARY_NAME);
    if (QFileInfo::exists(primary))
    {
        return primary;
    }
    const auto fallback =
        supportPath(QStringLiteral("support/streamlink/") + STREAMLINK_BINARY_NAME);
    if (QFileInfo::exists(fallback))
    {
        return fallback;
    }
    return {};
}

QString bundledPluginDirectory()
{
    const auto directory =
        supportPath(QStringLiteral("support/streamlink-plugins"));
    if (QFileInfo::exists(directory + QStringLiteral("/twitch.py")))
    {
        return directory;
    }
    return {};
}

QString bundledFfmpegExecutable()
{
    const QStringList candidates = {
        supportPath(QStringLiteral("support/streamlink/ffmpeg/ffmpeg.exe")),
        supportPath(QStringLiteral("support/streamlink/bin/ffmpeg.exe")),
        supportPath(QStringLiteral("support/media/ffmpeg.exe")),
        supportPath(QStringLiteral("support/media/ffmpeg")),
    };
    for (const auto &candidate : candidates)
    {
        if (QFileInfo::exists(candidate))
        {
            return candidate;
        }
    }
    return {};
}

QString getStreamlinkPath()
{
    if (getSettings()->streamlinkUseCustomPath)
    {
        const QString path = getSettings()->streamlinkPath;
        return path.trimmed() % "/" % STREAMLINK_BINARY_NAME;
    }

    const auto bundled = bundledStreamlinkExecutable();
    if (!bundled.isEmpty())
    {
        return bundled;
    }

    return STREAMLINK_BINARY_NAME.toString();
}

QString effectiveStreamlinkOpts()
{
    auto configured = getSettings()->streamlinkOpts.getValue().trimmed();
    const auto simplified = configured.simplified();
    // Older builds filled this with every public proxy, which made preview
    // sit on "loading" while each server was tried. The proxy dropdown picks one.
    if (simplified == LEGACY_STREAMLINK_OPTS.toString().simplified() ||
        simplified == DEFAULT_STREAMLINK_OPTS.toString().simplified())
    {
        getSettings()->streamlinkOpts.setValue(QString());
        return {};
    }
    if (configured.isEmpty())
    {
        return {};
    }
    if (configured.contains(QStringLiteral("twitch-proxy-playlist")) &&
        !configured.contains(QStringLiteral("proxy-playlist-fallback")))
    {
        configured += QStringLiteral(" --twitch-proxy-playlist-fallback");
    }
    return configured;
}

QString previewStreamlinkOpts()
{
    const auto choice =
        getSettings()->previewProxy.getValue().trimmed().toLower();
    if (choice.isEmpty() || choice == QStringLiteral("none"))
    {
        return {};
    }
    if (choice == QStringLiteral("custom"))
    {
        return effectiveStreamlinkOpts();
    }

    const char *url = nullptr;
    if (choice == QStringLiteral("firefox"))
    {
        url = "httpproxy://firefox.api.cdn-perfprod.com:2023";
    }
    else if (choice == QStringLiteral("chromium"))
    {
        url = "httpproxy://chromium.api.cdn-perfprod.com:2023";
    }
    else if (choice == QStringLiteral("na"))
    {
        url = "https://lb-na.cdn-perfprod.com";
    }
    else if (choice == QStringLiteral("eu"))
    {
        url = "https://lb-eu.cdn-perfprod.com";
    }
    else if (choice == QStringLiteral("eu2"))
    {
        url = "https://lb-eu2.cdn-perfprod.com";
    }
    else if (choice == QStringLiteral("eu4"))
    {
        url = "https://lb-eu4.cdn-perfprod.com";
    }
    else if (choice == QStringLiteral("eu5"))
    {
        url = "https://lb-eu5.cdn-perfprod.com";
    }
    else if (choice == QStringLiteral("as"))
    {
        url = "https://lb-as.cdn-perfprod.com";
    }
    else if (choice == QStringLiteral("sa"))
    {
        url = "https://lb-sa.cdn-perfprod.com";
    }
    else if (choice == QStringLiteral("luminous-as"))
    {
        url = "https://as.luminous.dev";
    }
    if (url == nullptr)
    {
        return {};
    }
    return QStringLiteral(
               "--twitch-proxy-playlist=%1 --twitch-proxy-playlist-fallback")
        .arg(QLatin1String(url));
}

QStringList bundledStreamlinkArguments(bool useAdblockPlugin)
{
    QStringList arguments;
    if (useAdblockPlugin)
    {
        const auto pluginDir = bundledPluginDirectory();
        if (!pluginDir.isEmpty())
        {
            arguments << QStringLiteral("--plugin-dirs") << pluginDir;
        }
    }
    const auto ffmpeg = bundledFfmpegExecutable();
    if (!ffmpeg.isEmpty())
    {
        arguments << QStringLiteral("--ffmpeg-ffmpeg") << ffmpeg;
    }
    return arguments;
}

void showStreamlinkNotFoundError()
{
    static auto *msg = new QErrorMessage;
    msg->setWindowTitle("Chatterino - streamlink not found");

    if (getSettings()->streamlinkUseCustomPath)
    {
        msg->showMessage("Unable to find Streamlink executable\nMake sure "
                         "your custom path is pointing to the DIRECTORY "
                         "where the streamlink executable is located");
    }
    else if (bundledStreamlinkExecutable().isEmpty())
    {
        msg->showMessage(
            "Unable to find Streamlink executable.\nIf you have Streamlink "
            "installed, you might need to enable the custom path option");
    }
    else
    {
        msg->showMessage(
            "Unable to start the bundled Streamlink executable.");
    }
}

void configureStreamlinkProcess(QProcess *process, bool useAdblockPlugin)
{
    const auto path = getStreamlinkPath();

    if (Version::instance().isFlatpak())
    {
        process->setProgram("flatpak-spawn");
        process->setArguments({"--host", path});
    }
    else
    {
        process->setProgram(path);
        process->setArguments(bundledStreamlinkArguments(useAdblockPlugin));
    }
}

QProcess *createStreamlinkProcess(bool useAdblockPlugin = true)
{
    auto *p = new QProcess;
    configureStreamlinkProcess(p, useAdblockPlugin);

    QObject::connect(p, &QProcess::errorOccurred, [=](auto err) {
        if (err == QProcess::FailedToStart)
        {
            showStreamlinkNotFoundError();
        }
        else
        {
            qCWarning(chatterinoStreamlink) << "Error occurred" << err;
        }

        p->deleteLater();
    });

    QObject::connect(
        p,
        static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(
            &QProcess::finished),
        [=](int, QProcess::ExitStatus) {
            p->deleteLater();
        });

    return p;
}

quint16 reserveLocalhostPort()
{
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0))
    {
        return 0;
    }
    const auto port = server.serverPort();
    server.close();
    return port;
}

QString extractLocalHttpUrl(const QString &text, quint16 port)
{
    const auto needle =
        QStringLiteral("http://127.0.0.1:%1/").arg(port);
    if (text.contains(needle, Qt::CaseInsensitive))
    {
        return needle;
    }
    const auto alt =
        QStringLiteral("http://localhost:%1/").arg(port);
    if (text.contains(alt, Qt::CaseInsensitive))
    {
        return QStringLiteral("http://127.0.0.1:%1/").arg(port);
    }
    return {};
}

StreamlinkQualitySelection qualitySelectionFromSettings(bool allowChooseDialog)
{
    StreamlinkQualitySelection selection;
    const auto preferredQuality = getSettings()->preferredQuality.getEnum();

    if (preferredQuality == StreamLinkPreferredQuality::Choose)
    {
        if (allowChooseDialog)
        {
            selection.quality.clear();
            return selection;
        }
        selection.quality = QStringLiteral("best");
        return selection;
    }

    QString exclude;
    if (preferredQuality == StreamLinkPreferredQuality::High)
    {
        exclude = QStringLiteral(">720p30");
        selection.quality = QStringLiteral("high,best");
    }
    else if (preferredQuality == StreamLinkPreferredQuality::Medium)
    {
        exclude = QStringLiteral(">540p30");
        selection.quality = QStringLiteral("medium,best");
    }
    else if (preferredQuality == StreamLinkPreferredQuality::Low)
    {
        exclude = QStringLiteral(">360p30");
        selection.quality = QStringLiteral("low,best");
    }
    else if (preferredQuality == StreamLinkPreferredQuality::AudioOnly)
    {
        selection.quality = QStringLiteral("audio,audio_only");
    }
    else
    {
        selection.quality = QStringLiteral("best");
    }

    if (!exclude.isEmpty())
    {
        selection.extraArguments << QStringLiteral("--stream-sorting-excludes")
                                 << exclude;
    }
    return selection;
}

}  // namespace

namespace chatterino {

StreamlinkQualitySelection streamlinkQualityForPreview()
{
    return qualitySelectionFromSettings(false);
}

void getStreamQualities(const QString &channelURL,
                        std::function<void(QStringList)> cb)
{
    auto *p = createStreamlinkProcess();

    QObject::connect(
        p,
        static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(
            &QProcess::finished),
        [=](int exitCode, QProcess::ExitStatus) {
            if (exitCode != 0)
            {
                qCWarning(chatterinoStreamlink) << "Got error code" << exitCode;
            }
            QString lastLine = QString(p->readAllStandardOutput());
            lastLine = lastLine.trimmed().split('\n').last().trimmed();
            if (lastLine.startsWith("Available streams: "))
            {
                QStringList options;
                QStringList split =
                    lastLine.right(lastLine.length() - 19).split(", ");

                for (auto i = split.length() - 1; i >= 0; i--)
                {
                    QString option = split.at(i);
                    if (option == "best)")
                    {
                        option = split.at(--i);

                        options << option.left(option.length() - 7);
                    }
                    else if (option.endsWith(" (worst)"))
                    {
                        options << option.left(option.length() - 8);
                    }
                    else if (option.endsWith(" (best)"))
                    {
                        options << option.left(option.length() - 7);
                    }
                    else
                    {
                        options << option;
                    }
                }

                cb(options);
            }
        });

    p->setArguments(p->arguments() +
                    QStringList{channelURL, "--default-stream=KKona"});

    p->start();
}

void openStreamlink(const QString &channelURL, const QString &quality,
                    QStringList extraArguments)
{
    const auto proc = std::unique_ptr<QProcess>(createStreamlinkProcess());
    auto arguments = proc->arguments()
                     << std::move(extraArguments) << channelURL << quality;

    arguments.removeAll(QString());
    arguments << QProcess::splitCommand(effectiveStreamlinkOpts());

    proc->setArguments(arguments);
    bool res = proc->startDetached();

    if (!res)
    {
        showStreamlinkNotFoundError();
    }
}

void openStreamlinkForChannel(const QString &channel, QStringView prefixURL)
{
    static const QString INFO_TEMPLATE("Opening %1 in Streamlink ...");

    SplitContainer *currentPage = getApp()
                                      ->getWindows()
                                      ->getLastSelectedWindow()
                                      ->getNotebook()
                                      .getSelectedPage();
    if (currentPage != nullptr)
    {
        auto *currentSplit = currentPage->getSelectedSplit();
        if (currentSplit != nullptr)
        {
            currentSplit->getChannel()->addSystemMessage(
                INFO_TEMPLATE.arg(channel));
        }
    }

    const auto target = channel.trimmed();
    const auto parsed = linkparser::parse(target);
    const bool isCompleteUrl =
        parsed && !parsed->hasPrefix(target) && !parsed->hasSuffix(target);
    const QString channelURL = isCompleteUrl ? target : prefixURL % target;

    auto selection = qualitySelectionFromSettings(true);
    if (selection.quality.isEmpty())
    {
        getStreamQualities(channelURL, [=](QStringList qualityOptions) {
            QualityPopup::showDialog(channelURL, qualityOptions);
        });
        return;
    }

    openStreamlink(channelURL, selection.quality, selection.extraArguments);
}

void resolveStreamlinkStreamUrl(
    const QString &channelLogin,
    const std::function<void(QString streamUrl, QString error)> &callback)
{
    const auto login = channelLogin.trimmed().toLower();
    if (login.isEmpty() || !callback)
    {
        if (callback)
        {
            callback({}, QStringLiteral("Missing channel."));
        }
        return;
    }

    const auto channelURL = QStringLiteral("https://www.twitch.tv/") + login;
    const auto selection = streamlinkQualityForPreview();
    const auto done = std::make_shared<bool>(false);
    const auto complete =
        [done, callback](QString streamUrl, QString error) {
            if (std::exchange(*done, true))
            {
                return;
            }
            callback(std::move(streamUrl), std::move(error));
        };
    auto start = std::make_shared<std::function<void(bool)>>();
    *start = [start, complete, channelURL, login, selection](bool adblock) {
        auto *process = createStreamlinkProcess(adblock);
        QPointer<QProcess> guarded(process);
        auto arguments = process->arguments();
        arguments << QStringLiteral("--stream-url");
        arguments << selection.extraArguments;
        arguments << channelURL << selection.quality;
        if (adblock)
        {
            arguments << QProcess::splitCommand(effectiveStreamlinkOpts());
        }
        arguments.removeAll(QString());
        process->setArguments(arguments);

        QObject::connect(
            process,
            static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(
                &QProcess::finished),
            process,
            [guarded, complete, start, adblock, login](int exitCode,
                                                       QProcess::ExitStatus) {
                if (!guarded)
                {
                    return;
                }
                const auto stdoutText =
                    QString::fromUtf8(guarded->readAllStandardOutput()).trimmed();
                const auto stderrText =
                    QString::fromUtf8(guarded->readAllStandardError()).trimmed();
                QString url;
                for (const auto &line :
                     stdoutText.split('\n', Qt::SkipEmptyParts))
                {
                    const auto trimmed = line.trimmed();
                    if (trimmed.startsWith(QStringLiteral("http://"),
                                           Qt::CaseInsensitive) ||
                        trimmed.startsWith(QStringLiteral("https://"),
                                           Qt::CaseInsensitive))
                    {
                        url = trimmed;
                    }
                }
                if (exitCode == 0 && !url.isEmpty())
                {
                    complete(url, {});
                    return;
                }
                if (adblock)
                {
                    (*start)(false);
                    return;
                }
                QString error = stderrText.isEmpty() ? stdoutText : stderrText;
                if (error.contains(QStringLiteral("No playable streams"),
                                   Qt::CaseInsensitive))
                {
                    error = QStringLiteral("%1 is not live right now.").arg(login);
                }
                else if (error.isEmpty())
                {
                    error = QStringLiteral(
                        "Streamlink could not resolve a stream URL.");
                }
                else
                {
                    error = error.split('\n').last().trimmed();
                }
                complete({}, error);
            });

        QObject::connect(
            process, &QProcess::errorOccurred, process,
            [complete, start, adblock](QProcess::ProcessError err) {
                if (err != QProcess::FailedToStart)
                {
                    return;
                }
                if (adblock)
                {
                    (*start)(false);
                    return;
                }
                complete({},
                         QStringLiteral(
                             "Streamlink was not found. Rebuild with the "
                             "bundled Streamlink package or set a custom path "
                             "in Settings → External tools."));
            });

        process->start();
    };
    (*start)(true);
}

void startStreamlinkHttpPreview(
    const QString &channelLogin,
    const std::function<void(QProcess *process, QString localUrl, QString error)>
        &callback)
{
    const auto login = channelLogin.trimmed().toLower();
    if (login.isEmpty() || !callback)
    {
        if (callback)
        {
            callback(nullptr, {}, QStringLiteral("Missing channel."));
        }
        return;
    }

    const auto channelURL = QStringLiteral("https://www.twitch.tv/") + login;
    const auto selection = streamlinkQualityForPreview();
    const auto done = std::make_shared<bool>(false);
    const auto complete =
        [done, callback](QProcess *process, QString localUrl, QString error) {
            if (std::exchange(*done, true))
            {
                if (process != nullptr)
                {
                    process->kill();
                    process->deleteLater();
                }
                return;
            }
            callback(process, std::move(localUrl), std::move(error));
        };

    const auto proxyOpts = previewStreamlinkOpts();
    auto start = std::make_shared<std::function<void(bool)>>();
    *start = [start, complete, channelURL, login, selection,
              proxyOpts](bool adblock) {
        const auto port = reserveLocalhostPort();
        if (port == 0)
        {
            complete(nullptr, {},
                     QStringLiteral("Could not reserve a local preview port."));
            return;
        }

        auto *process = new QProcess;
        configureStreamlinkProcess(process, adblock);
        auto arguments = process->arguments();
        arguments << QStringLiteral("--player-external-http");
        arguments << QStringLiteral("--player-external-http-interface");
        arguments << QStringLiteral("127.0.0.1");
        arguments << QStringLiteral("--player-external-http-port");
        arguments << QString::number(port);
        arguments << QStringLiteral("--http-timeout") << QStringLiteral("8");
        arguments << selection.extraArguments;
        arguments << channelURL << selection.quality;
        if (adblock && !proxyOpts.isEmpty())
        {
            arguments << QProcess::splitCommand(proxyOpts);
        }
        arguments.removeAll(QString());
        process->setArguments(arguments);

        const auto expectedUrl =
            QStringLiteral("http://127.0.0.1:%1/").arg(port);
        auto output = std::make_shared<QString>();
        auto settled = std::make_shared<bool>(false);

        const auto finishFailure =
            [complete, start, adblock, login, process, settled](QString error) {
                if (std::exchange(*settled, true))
                {
                    return;
                }
                process->kill();
                process->deleteLater();
                if (adblock)
                {
                    (*start)(false);
                    return;
                }
                if (error.contains(QStringLiteral("No playable streams"),
                                   Qt::CaseInsensitive))
                {
                    error =
                        QStringLiteral("%1 is not live right now.").arg(login);
                }
                else if (error.isEmpty())
                {
                    error = QStringLiteral(
                        "Streamlink could not start a local preview stream.");
                }
                else
                {
                    error = error.split('\n').last().trimmed();
                }
                complete(nullptr, {}, error);
            };

        const auto tryAccept = [complete, process, expectedUrl, output, port,
                                settled]() {
            if (*settled)
            {
                return;
            }
            const auto url = extractLocalHttpUrl(*output, port);
            if (url.isEmpty())
            {
                return;
            }
            if (std::exchange(*settled, true))
            {
                return;
            }
            complete(process, expectedUrl, {});
        };

        QObject::connect(process, &QProcess::readyReadStandardOutput, process,
                         [process, output, tryAccept] {
                             *output += QString::fromUtf8(
                                 process->readAllStandardOutput());
                             tryAccept();
                         });
        QObject::connect(process, &QProcess::readyReadStandardError, process,
                         [process, output, tryAccept] {
                             *output += QString::fromUtf8(
                                 process->readAllStandardError());
                             tryAccept();
                         });

        QObject::connect(
            process,
            static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(
                &QProcess::finished),
            process,
            [finishFailure, output, settled](int, QProcess::ExitStatus) {
                if (*settled)
                {
                    return;
                }
                finishFailure(output->trimmed());
            });

        QObject::connect(
            process, &QProcess::errorOccurred, process,
            [finishFailure, start, adblock, settled,
             process](QProcess::ProcessError err) {
                if (err != QProcess::FailedToStart || *settled)
                {
                    return;
                }
                if (adblock)
                {
                    if (std::exchange(*settled, true))
                    {
                        return;
                    }
                    process->deleteLater();
                    (*start)(false);
                    return;
                }
                finishFailure(QStringLiteral(
                    "Streamlink was not found. Rebuild with the "
                    "bundled Streamlink package or set a custom path "
                    "in Settings → External tools."));
            });

        QTimer::singleShot(45000, process, [finishFailure, settled] {
            if (*settled)
            {
                return;
            }
            finishFailure(QStringLiteral(
                "Timed out waiting for Streamlink to open a local stream."));
        });

        process->start();
    };
    (*start)(!proxyOpts.isEmpty());
}

}  // namespace chatterino
