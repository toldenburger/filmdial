// filmdial — import photos from a Fujifilm X-S10, labelled with their recipe.

#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QLibrary>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <memory>

#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "backend.h"
#include "cli.h"
#include "fileopener.h"
#include "notifier.h"
#include "singlewindow.h"
#include "theme.h"
#include "translator.h"

namespace {

// NVIDIA's Vulkan driver takes some 120 ms to load and start, a third of the
// time to the first frame. Qt Quick only begins on it once the window shows;
// here another thread does it while the window is being made, and Qt's own
// instance is then there at once. Without Vulkan nothing happens. The struct is
// VkInstanceCreateInfo, written out so the build needs no Vulkan headers.
void wakeVulkan() {
    struct {
        int type = 1;  // VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO
        const void *next = nullptr;
        quint32 flags = 0;
        const void *application = nullptr;
        quint32 layerCount = 0;
        const char *const *layers = nullptr;
        quint32 extensionCount = 0;
        const char *const *extensions = nullptr;
    } info;
    void *instance = nullptr;  // kept: the driver stays loaded with it
    using Create = int (*)(const void *, const void *, void **);
    QLibrary vulkan("vulkan", 1);
    if (const auto create = reinterpret_cast<Create>(vulkan.resolve("vkCreateInstance")))
        create(&info, nullptr, &instance);
}

} // namespace

int main(int argc, char *argv[]) {
#ifdef __GLIBC__
    // Pictures come and go by the megabyte. glibc learns to keep blocks of
    // that size in its heap, where they leave holes it can't give back; with
    // a fixed limit each goes straight back to the system.
    mallopt(M_MMAP_THRESHOLD, 256 * 1024);
#endif
    // Commands need no display, so they start no GUI.
    {
        QStringList args;
        for (int i = 0; i < argc; ++i)
            args << QString::fromLocal8Bit(argv[i]);
        if (Cli::handles(args)) {
            QCoreApplication core(argc, argv);
            return Cli::run(args);
        }
    }

    // NVIDIA's OpenGL driver (620.85, 2026-12) crashes Qt Quick windows at
    // random on presenting a frame, any Qt Quick window, threaded render loop
    // or not. Its Vulkan driver doesn't, so with the NVIDIA driver loaded
    // Qt Quick draws with Vulkan. QSG_RHI_BACKEND set by the user still wins,
    // and offscreen runs (tests, screenshots) are left alone.
    if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND") && QFile::exists("/proc/driver/nvidia/version")
        && qgetenv("QT_QPA_PLATFORM") != "offscreen")
        qputenv("QSG_RHI_BACKEND", "vulkan");
    std::unique_ptr<QThread> waking;
    if (qgetenv("QSG_RHI_BACKEND") == "vulkan") {
        waking.reset(QThread::create(wakeVulkan));
        waking->start();
    }
    const auto woken = qScopeGuard([&] { if (waking) waking->wait(); });
    // Qt takes it out of the environment.
    const QString token = qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
    QGuiApplication app(argc, argv);
    app.setApplicationName("filmdial");
    app.setApplicationVersion(Cli::version);

    // `filmdial photo.RAF` (or opening one from a file manager) shows that
    // photo in the viewer.
    const QStringList files = app.arguments().mid(1);
    const QString file = !files.isEmpty() && QFileInfo(files.first()).isFile() ? QFileInfo(files.first()).absoluteFilePath() : QString();
    // A screenshot is always of a window of its own.
    SingleWindow single;
    if (!qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT")) {
        if (single.passOn(file, token))
            return 0;
        single.listen();
    }

    // Matches the window to filmdial.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    // On macOS the bundle has the icon, in the shape the Dock wants.
#ifndef Q_OS_MACOS
    app.setDesktopFileName("filmdial");
    app.setWindowIcon(QIcon::fromTheme("filmdial", QIcon(":/filmdial.svg")));
#endif

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;
    backend.setNotifier(Notifier::send);
    if (!file.isEmpty())
        backend.setViewing(file);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    // Settings' names and the like are translated in C++.
    QObject::connect(&translator, &Translator::changed, &backend, &Backend::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.setInitialProperties({{"greets", true}});
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    const auto open = [&backend, &engine](const QString &path) {
        if (!QFileInfo(path).isFile())
            return;
        backend.setViewing(QFileInfo(path).absoluteFilePath());
        engine.rootObjects().constFirst()->setProperty("page", "viewer");
    };
    FileOpener opener(open);
    app.installEventFilter(&opener);

    // The window comes back when Filmdial is started again, closed or not.
    const auto show = [&engine] {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (!window)
            return;
        if (!window->isVisible())
            window->show();
        else if (window->windowStates() & Qt::WindowMinimized)
            window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
        window->raise();
        window->requestActivate();
    };
    QObject::connect(&single, &SingleWindow::asked, &app, [open, show](const QString &path, const QString &permission) {
        if (!permission.isEmpty())
            qputenv("XDG_ACTIVATION_TOKEN", permission.toUtf8());
        if (!path.isEmpty())
            open(path);
        show();
    });
#ifdef Q_OS_MACOS
    // There, opening it again or a click in the Dock only says it's active.
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app, [&engine, show](Qt::ApplicationState state) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (state == Qt::ApplicationActive && window && !window->isVisible())
            show();
    });
#endif

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
