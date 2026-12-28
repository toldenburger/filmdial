#pragma once

#include <QString>

// A shortcut as people know it. Written as on Linux ("Ctrl+Shift+C"); Qt has
// Command do what Ctrl does there on a Mac, whose keys are named otherwise.
inline QString keyNames(QString keys, bool mac) {
    if (!mac)
        return keys;
    if (keys == "Delete")
        return "⌘⌫";
    return keys.replace("Ctrl+Shift+", "⇧⌘").replace("Ctrl+", "⌘").replace("Enter", "↩").replace("Backspace", "⌫");
}
