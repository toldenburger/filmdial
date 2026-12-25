#pragma once

#include <QStringList>

// Commands that need no window, for scripts and agents:
//
//   filmdial convert <RAF>... --slot C1 [--json]
//
// Each RAF is converted by the camera (USB RAW CONV./BACKUP RESTORE mode)
// with the recipe of a custom slot, as last read from the camera, and saved
// beside it. Exit 0 when every conversion worked, 1 otherwise; errors on
// stderr.
namespace Cli {

// The app's version, for --version and the window.
inline constexpr char version[] = "0.1.0";

bool handles(const QStringList &args);
int run(const QStringList &args);

} // namespace Cli
