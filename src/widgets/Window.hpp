// SPDX-FileCopyrightText: 2016 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWindow.hpp"

#include <pajlada/settings/setting.hpp>
#include <pajlada/signals/signal.hpp>
#include <pajlada/signals/signalholder.hpp>

#include <QByteArray>
#include <QPointer>

namespace chatterino {

class PixmapButton;
class LabelButton;
class Theme;
class UpdateDialog;
class SplitNotebook;
class Channel;
class Split;
class StreamPreviewWidget;

/**
 * @exposeenum c2.WindowType
 */
enum class WindowType { Main, Popup, Attached };

class Window : public BaseWindow
{
    Q_OBJECT

public:
    explicit Window(WindowType type, QWidget *parent);

    WindowType getType();
    SplitNotebook &getNotebook();

    void toggleTheaterPreview(Split *split);
    bool isTheaterPreview() const;
    bool isTheaterSplit(const Split *split) const;
    void theaterSplitHidden(Split *split);
    void theaterSplitShown(Split *split);
    void theaterChannelChanged(Split *split);

    pajlada::Signals::NoArgSignal closed;

protected:
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;
    void themeChangedEvent() override;

private:
    void addCustomTitlebarButtons();
    void addDebugStuff(
        std::map<QString, std::function<QString(std::vector<QString>)>>
            &actions);
    void addShortcuts() override;
    void addLayout();
    void onAccountSelected();
    void addMenuBar();

    void enterTheaterPreview(Split *split, bool applyWindowState);
    void exitTheaterPreview();
    void applyTheaterWindowState();
    void syncTheaterToSelectedSplit();
    QString theaterLoginFor(Split *split) const;

    WindowType type_;

    SplitNotebook *notebook_;
    LabelButton *userLabel_ = nullptr;
    LabelButton *adminLabel_ = nullptr;
    std::shared_ptr<UpdateDialog> updateDialogHandle_;

    pajlada::Signals::SignalHolder signalHolder_;

    PixmapButton *streamerModeTitlebarIcon_ = nullptr;
    void updateStreamerModeIcon();

    bool theaterActive_ = false;
    bool theaterSyncQueued_ = false;
    QByteArray theaterSavedGeometry_;
    QPointer<Split> theaterSplit_;
    StreamPreviewWidget *theaterPreview_ = nullptr;
    bool theaterDrawerWasOpen_ = false;

    friend class Notebook;
};

}
