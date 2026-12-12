#include "ui/FileDrag.h"
#include "ui/TabStrip.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMenu>

static void check(bool condition, const char *message)
{
    if (!condition)
        qFatal("Failed: %s", message);
}

static void checkPreview()
{
    QWidget source;
    QDrag drag(&source);
    QPixmap icon(32, 32);
    icon.fill(Qt::red);
    for (qreal scale : {1.0, 1.5, 2.0}) {
        for (int count : {1, 2, 10000}) {
            FileDrag::setPreview(&drag, QIcon(icon), count, scale);
            const auto preview = drag.pixmap();
            check(drag.hotSpot() == QPoint(2, 2), "stable logical hotspot");
            check(preview.devicePixelRatio() == scale, "display scale");
            check(preview.deviceIndependentSize().width() < 120
                  && preview.deviceIndependentSize().height() <= 54, "bounded preview");
            const auto pixels = preview.toImage();
            check(pixels.pixelColor(QPoint(26, 28) * scale) == QColor(Qt::red), "pressed icon");
            check(pixels.pixelColor(drag.hotSpot() * scale).alpha() == 0, "clear pointer");
        }
    }
}

static void checkTabs()
{
    TabStrip strip;
    strip.resize(550, TabStrip::kHeight);
    for (int i = 0; i < 10; ++i)
        strip.insertTab(i, {}, QStringLiteral("Folder %1").arg(i), QString::number(i));
    strip.setCurrentIndex(1);
    strip.show();
    QApplication::processEvents();

    int clicked = -1;
    QObject::connect(&strip, &TabStrip::tabClicked, [&clicked](int index) { clicked = index; });
    QTimer::singleShot(0, &strip, [] {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        check(menu && menu->actions().size() == 10, "all tabs accessible in overflow");
        check(menu->actions().at(1)->isChecked(), "active tab marked");
        menu->setActiveAction(menu->actions().last());
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(menu, &enter);
    });
    const QPoint pos(strip.width() - 18, 18);
    QMouseEvent press(QEvent::MouseButtonPress, pos, strip.mapToGlobal(pos),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&strip, &press);
    check(clicked == 9 && strip.currentIndex() == 9, "switch to hidden tab");
    strip.removeTab(9);
    check(strip.currentIndex() == 8, "closing last tab selects neighbour");
}

static void checkLoneTabDrag()
{
    TabStrip strip;
    strip.resize(550, TabStrip::kHeight);
    strip.insertTab(0, {}, QStringLiteral("Only"), QStringLiteral("Only"));
    strip.setCurrentIndex(0);
    strip.show();
    QApplication::processEvents();

    bool dragged = false;
    bool torn = false;
    QObject::connect(&strip, &TabStrip::windowDragRequested,
                     [&dragged](const QPoint &) { dragged = true; });
    QObject::connect(&strip, &TabStrip::tearOffRequested,
                     [&torn](int, const QPoint &) { torn = true; });

    const QPoint start(60, 18);
    QMouseEvent press(QEvent::MouseButtonPress, start, strip.mapToGlobal(start),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&strip, &press);
    const QPoint end(130, 18);
    QMouseEvent move(QEvent::MouseMove, end, strip.mapToGlobal(end),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&strip, &move);
    check(dragged && !torn, "lone tab dragged sideways moves the window");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    checkPreview();
    checkTabs();
    checkLoneTabDrag();
}
