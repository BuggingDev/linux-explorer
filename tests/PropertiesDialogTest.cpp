#include "ui/PreviewPane.h"
#include <QPlainTextEdit>
#include "ui/PropertiesDialog.h"

#include <QApplication>
#include <QDir>
#include <QTabWidget>
#include <QSettings>
#include <QMessageBox>
#include <QTimer>
#include <QAbstractButton>
#include "model/FileOps.h"
#include "ui/SnapshotPath.h"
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

    check(snapshotItemPath("/", "/home/a", 42) == "/.snapshots/42/snapshot/home/a", "root volume");
    check(snapshotItemPath("/home", "/home/a", 42) == "/home/.snapshots/42/snapshot/a", "subvolume");
    check(snapshotItemPath("/home", "/home2/a", 42).isEmpty(), "unrelated volume");
    check(snapshotItemPath("/home", "/home/../etc", 42).isEmpty(), "outside volume");
    QTemporaryDir dir;
    check(dir.isValid(), "temp dir");

    QFile text(dir.filePath(QStringLiteral("notes.txt")));
    check(text.open(QIODevice::WriteOnly), "text file");
    text.write("quarterly numbers\n");
    text.close();

    {
        PreviewPane pane;
        auto *view = pane.findChild<QPlainTextEdit *>();
        check(view && view->isReadOnly(), "read-only preview");
        QFile large(dir.filePath("large.txt"));
        check(large.open(QIODevice::WriteOnly), "large file");
        large.write(QByteArray(90000, 'A'));
        large.close();
        const KFileItem big(QUrl::fromLocalFile(large.fileName()));
        const KFileItem small(QUrl::fromLocalFile(text.fileName()));
        pane.setItems({big});
        for (int wait = 0; view->isHidden() && wait < 300; ++wait)
            pump(10);
        check(view->toPlainText().size() == 65536, "preview size limit");
        pane.setItems({big});
        pane.setItems({small});
        for (int wait = 0; view->isHidden() && wait < 300; ++wait)
            pump(10);
        check(view->toPlainText() == "quarterly numbers\n", "latest selection wins");
        pane.setItems({small, big});
        check(view->isHidden() && view->toPlainText().isEmpty(), "clear on multi-selection");
        large.remove();
    }

    QImage image(4, 3, QImage::Format_RGB32);
    image.fill(Qt::darkBlue);
    const QString imagePath = dir.filePath(QStringLiteral("chart.png"));
    check(image.save(imagePath), "image file");

    QDir().mkdir(dir.filePath(QStringLiteral("Reports")));

    app.setOrganizationName("ExplorerRecoveryTest");
    app.setApplicationName("Test");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    const QString transferKey = QStringLiteral("InterruptedTransfers/test");
    const QString target = dir.filePath("Reports");
    QSettings().setValue(transferKey, QStringList{target, text.fileName()});
    for (const auto choice : {QMessageBox::Cancel, QMessageBox::Retry}) {
        QTimer::singleShot(0, &app, [choice] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            check(box && box->button(choice), "transfer confirmation");
            box->button(choice)->click();
        });
        FileOps::recoverTransfers(nullptr);
        check(QSettings().contains(transferKey) == (choice == QMessageBox::Cancel), "cancel preserves recovery");
    }
    QFile restored(dir.filePath("Reports/notes.txt"));
    for (int i = 0; i < 100 && !restored.exists(); ++i)
        pump(20);
    pump(100);
    check(text.exists() && restored.open(QIODevice::ReadOnly)
          && restored.readAll() == "quarterly numbers\n", "retry copies and preserves source");

    const QList<QUrl> urls = {
        QUrl::fromLocalFile(text.fileName()),
        QUrl::fromLocalFile(imagePath),
        QUrl::fromLocalFile(dir.filePath(QStringLiteral("Reports"))),
    };
    for (const QUrl &url : urls) {
        auto *dialog = new PropertiesDialog(KFileItem(url));
        dialog->show();
        QCoreApplication::processEvents();
        auto *tabs = dialog->findChild<QTabWidget *>();
        check(tabs && tabs->count() >= 4, "lazy pages present");
        for (int index : {2, 3}) {
            tabs->setCurrentIndex(index);
            check(tabs->currentWidget()->layout(), "lazy page built");
        }
        // Gone at once, while any extraction is still in flight
        delete dialog;
        pump(300);
        check(QCoreApplication::closingDown() == false, "survived close during extraction");
    }

    // And one left open long enough for its rows to land.
    auto *dialog = new PropertiesDialog(KFileItem(urls.at(1)));
    dialog->show();
    dialog->findChild<QTabWidget *>()->setCurrentIndex(2);
    pump(500);
    check(dialog->isVisible(), "dialog stays up");
    delete dialog;
    pump(100);
}
