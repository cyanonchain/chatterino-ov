#pragma once

#include <QColor>
#include <QString>

namespace chatterino {

struct SettingsTheme {
    QColor background;
    QColor surface;
    QColor raisedSurface;
    QColor text;
    QColor mutedText;
    QColor accent;
    QColor selectionSurface;
    QString interfaceFontFamily;
    int interfaceFontSize;
};

inline const SettingsTheme &settingsTheme()
{
    static const SettingsTheme value{
        .background = QColor(QStringLiteral("#050303")),
        .surface = QColor(QStringLiteral("#14090b")),
        .raisedSurface = QColor(QStringLiteral("#2a1014")),
        .text = QColor(QStringLiteral("#f6eeee")),
        .mutedText = QColor(QStringLiteral("#c4a0a4")),
        .accent = QColor(QStringLiteral("#cc1f30")),
        .selectionSurface = QColor(QStringLiteral("#3a1218")),
        .interfaceFontFamily = QStringLiteral("Gabarito"),
        .interfaceFontSize = 10,
    };
    return value;
}

}
