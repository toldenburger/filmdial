#pragma once

#include <QString>

namespace Notifier {

// A notification from the desktop, for when there's no window to say it in.
// On macOS there is none: the app's icon stays in the Dock there, and a click
// on it brings the window back.
void send(const QString &title, const QString &body);

} // namespace Notifier
