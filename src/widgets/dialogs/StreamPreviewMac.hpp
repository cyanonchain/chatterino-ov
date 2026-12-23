#pragma once

#include <QString>

#include <functional>

class QWidget;

namespace chatterino {

using MacStreamPreviewError = std::function<void(const QString &)>;

void *createMacStreamPreview(QWidget *surface,
                             const QString &documentStartScript,
                             MacStreamPreviewError onError);
void navigateMacStreamPreview(void *preview, const QString &url);
void resizeMacStreamPreview(void *preview, QWidget *surface);
void closeMacStreamPreview(void *preview);

}  // namespace chatterino
