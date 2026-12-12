#include "ui/PropertiesDialog.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QThread>

// The Details and Previous Versions tabs run their reads on worker threads
// and fill in when the answer lands. Closing the dialog first must be a
// quiet no-op, not a crash: the watchers outlive the dialog and discard
// their results. Folders skip the extraction reading altogether.
static void check(bool condition, const char *message)
{
    if (!condition)
        qFatal("Failed: %s", message);
}

static void pump(int ms)
{
    for (int waited = 0; waited < ms; waited += 10) {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    QTemporaryDir dir;
    check(dir.isValid(), "temp dir");

    QFile text(dir.filePath(QStringLiteral("notes.txt")));
    check(text.open(QIODevice::WriteOnly), "text file");
    text.write("quarterly numbers\n");
    text.close();

    QImage image(4, 3, QImage::Format_RGB32);
    image.fill(Qt::darkBlue);
    const QString imagePath = dir.filePath(QStringLiteral("chart.png"));
    check(image.save(imagePath), "image file");

    QDir().mkdir(dir.filePath(QStringLiteral("Reports")));

    const QList<QUrl> urls = {
        QUrl::fromLocalFile(text.fileName()),
        QUrl::fromLocalFile(imagePath),
        QUrl::fromLocalFile(dir.filePath(QStringLiteral("Reports"))),
    };
    for (const QUrl &url : urls) {
        auto *dialog = new PropertiesDialog(KFileItem(url));
        dialog->show();
        QCoreApplication::processEvents();
        // Gone at once, while any extraction is still in flight
        delete dialog;
        pump(300);
        check(QCoreApplication::closingDown() == false, "survived close during extraction");
    }

    // And one left open long enough for its rows to land.
    auto *dialog = new PropertiesDialog(KFileItem(urls.at(1)));
    dialog->show();
    pump(500);
    check(dialog->isVisible(), "dialog stays up");
    delete dialog;
    pump(100);
}
