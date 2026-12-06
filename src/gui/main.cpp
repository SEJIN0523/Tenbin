// Tenbin GUI entry point.
//   tenbin-gui                         normal start
//   tenbin-gui --results-dir DIR       read / write results in DIR
//   tenbin-gui --screenshots DIR       render every page to PNG and exit (CI)
// SPDX-License-Identifier: MIT
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>

#include "backend.hpp"

namespace {

QString g_log_path;

// In screenshot mode every Qt message (QML errors included) also goes to a file.
void log_handler(QtMsgType, const QMessageLogContext&, const QString& msg) {
    std::fprintf(stderr, "%s\n", msg.toLocal8Bit().constData());
    if (g_log_path.isEmpty()) return;
    QFile f(g_log_path);
    if (f.open(QIODevice::Append | QIODevice::Text)) f.write((msg + "\n").toUtf8());
}

// Renders each page in turn, then a short real run, then quits.
void schedule_screenshots(QQuickWindow* win, QObject* root, Backend* backend, const QString& dir) {
    QDir().mkpath(dir);
    auto pages = std::make_shared<QStringList>(
        QStringList{"run", "result", "compare", "recommend", "history", "hardware"});
    auto shoot = std::make_shared<std::function<void()>>();
    *shoot = [=] {
        if (pages->isEmpty()) {
            // A real (tiny) run so the progress screen is captured too.
            QMetaObject::invokeMethod(root, "showPage", Q_ARG(QVariant, QVariant(QStringLiteral("run"))));
            QObject::connect(backend, &Backend::runFinished, win, [=](bool, const QString&) {
                QTimer::singleShot(800, win, [=] {
                    QMetaObject::invokeMethod(root, "showPage", Q_ARG(QVariant, QVariant(QStringLiteral("result"))));
                    QTimer::singleShot(800, win, [=] {
                        win->grabWindow().save(dir + "/7-result-after-run.png");
                        QGuiApplication::quit();
                    });
                });
            });
            backend->startRun("smoke", "CI screenshot", "", 0);
            QTimer::singleShot(2500, win, [=] { win->grabWindow().save(dir + "/0-running.png"); });
            return;
        }
        static int n = 0;
        const QString page = pages->takeFirst();
        QMetaObject::invokeMethod(root, "showPage", Q_ARG(QVariant, QVariant(page)));
        QTimer::singleShot(900, win, [=] {
            win->grabWindow().save(QString("%1/%2-%3.png").arg(dir).arg(++n).arg(page));
            (*shoot)();
        });
    };
    QTimer::singleShot(1200, win, [=] { (*shoot)(); });
}

}  // namespace

int main(int argc, char* argv[]) {
    // The engine uses "tenbin __noop" to time process launches; never open a window for it.
    if (argc > 1 && std::strcmp(argv[1], "__noop") == 0) return 0;

    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--screenshots") == 0) {
            QDir().mkpath(QString::fromLocal8Bit(argv[i + 1]));
            g_log_path = QString::fromLocal8Bit(argv[i + 1]) + "/log.txt";
            qInstallMessageHandler(log_handler);
        }

    QGuiApplication app(argc, argv);
    app.setApplicationName("Tenbin");
    app.setOrganizationName("Tenbin");

    QString screenshot_dir;
    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i) {
        if (args[i] == "--results-dir" && i + 1 < args.size()) qputenv("TENBIN_RESULTS_DIR", args[++i].toUtf8());
        else if (args[i] == "--screenshots" && i + 1 < args.size()) screenshot_dir = args[++i];
    }

    auto* backend = new Backend(&app);
    qmlRegisterSingletonInstance("Tenbin.Backend", 1, 0, "Backend", backend);

    QQmlApplicationEngine engine;
    engine.addImportPath("qrc:/");
    engine.load(QUrl(QStringLiteral("qrc:/TenbinUi/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    if (!screenshot_dir.isEmpty()) {
        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!win) return 2;
        schedule_screenshots(win, win, backend, screenshot_dir);
    }
    return app.exec();
}
