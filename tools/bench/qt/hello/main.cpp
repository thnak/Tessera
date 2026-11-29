// SPDX-License-Identifier: MIT
#include "bench_harness.hpp"

#include <QQuickView>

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

    tessera_bench::FrameRecorder recorder(&view, "qt-hello", opts, main_timer);
    view.show();
    app.exec();
    recorder.print_json();
    return 0;
}
