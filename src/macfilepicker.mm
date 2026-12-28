// Folders chosen in macOS' own open panel.
#include "filepicker.h"

#include <QDir>
#include <QPointer>

#import <AppKit/AppKit.h>

namespace {

class MacFilePicker : public FilePicker {
public:
    using FilePicker::FilePicker;
    ~MacFilePicker() override { [m_panel cancel:nil]; }

    void chooseFolder(const QString &title, const QString &accept, const QString &start, Purpose purpose) override {
        // A new question replaces one still open.
        [m_panel cancel:nil];
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        m_panel = panel;
        panel.canChooseFiles = NO;
        panel.canChooseDirectories = YES;
        panel.canCreateDirectories = YES;
        panel.allowsMultipleSelection = NO;
        // The panel has no title bar to put a title in.
        panel.message = title.toNSString();
        panel.prompt = accept.toNSString();
        panel.directoryURL = [NSURL fileURLWithPath:(QDir(start).exists() ? start : QDir::homePath()).toNSString()
                                        isDirectory:YES];
        const QPointer<MacFilePicker> self(this);
        const auto answered = ^(NSModalResponse answer) {
            if (self && self->m_panel == panel)
                self->m_panel = nil;
            if (self && answer == NSModalResponseOK && panel.URL)
                emit self->folderChosen(QString::fromNSString(panel.URL.path), purpose);
        };
        if (NSWindow *window = NSApp.mainWindow)
            [panel beginSheetModalForWindow:window completionHandler:answered];
        else
            [panel beginWithCompletionHandler:answered];
    }

private:
    NSOpenPanel *m_panel = nil;
};

} // namespace

FilePicker *FilePicker::create(QObject *parent) { return new MacFilePicker(parent); }
