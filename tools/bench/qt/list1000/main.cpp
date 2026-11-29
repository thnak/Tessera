// SPDX-License-Identifier: MIT
#include "bench_harness.hpp"

#include <QQuickItem>
#include <QQuickView>

namespace {
constexpr double kScrollStepPx = 8.0; // fixed pixels per frame, independent of frame time
}

int main(int argc, char** argv) {
    QElapsedTimer main_timer;
    main_timer.start();
    const auto opts = tessera_bench::parse_options(argc, argv);
    QGuiApplication app(argc, argv);

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (view.status() != QQuickView::Ready) {
        return 2;
    }
    view.resize(800, 600);

    QQuickItem* list = view.rootObject()->findChild<QQuickItem*>(QStringLiteral("list"));
    if (list == nullptr) {
        return 3;
    }

    double content_y = 0.0;
    tessera_bench::FrameRecorder recorder(&view, "qt-list1000", opts, main_timer, [&](int) {
        content_y += kScrollStepPx;
        if (content_y > 1000 * 40 - 600) {
            content_y = 0.0; // wrap instead of overscrolling
        }
        list->setProperty("contentY", content_y);
    });
    view.show();
    app.exec();
    recorder.print_json();
    return 0;
}
