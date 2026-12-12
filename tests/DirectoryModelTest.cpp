#include "DirectoryModel.h"
#include "Settings.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>

static void check(bool ok, const char *message)
{
    if (!ok)
        qFatal("%s", message);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir root;
    check(root.isValid(), "creating temporary test directory");
    app.setOrganizationName(QStringLiteral("ExplorerTests"));
    app.setApplicationName(QStringLiteral("DirectoryModel"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());

    QDir dir(root.path());
    check(dir.mkpath("first/zebra") && dir.mkdir("second"), "creating test folders");
    auto create = [&dir](const QString &name) {
        QFile file(dir.filePath(name));
        check(file.open(QIODevice::WriteOnly), "creating test file");
        file.write("example");
    };
    create("first/Beta.txt");
    create("first/alpha[1].txt");
    create("first/gamma.png");
    create("second/d.txt");
    create("second/c.txt");

    DirectoryModel model;
    auto names = [&] {
        QStringList list;
        for (int row = 0; row < model.rowCount(); ++row) {
            const auto index = model.model()->index(row, 0);
            const auto url = model.itemForIndex(index).url();
            check(model.indexForUrl(url) == index, "row must map back to its URL");
            list << index.data().toString();
        }
        return list;
    };
    auto waitFor = [&](const QStringList &expected) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 4500) {
            app.processEvents();
            if (names() == expected)
                return;
            QThread::msleep(10);
        }
        qFatal("Expected %s, got %s", qPrintable(expected.join(", ")), qPrintable(names().join(", ")));
    };
    model.setUrl(QUrl::fromLocalFile(dir.filePath("first")));
    const QStringList original{"zebra", "alpha[1].txt", "Beta.txt", "gamma.png"};
    waitFor(original);
    model.setFilter("ALPHA[1]");
    waitFor({"alpha[1].txt"});
    model.setFilter(".txt", [](const KFileItem &item) { return item.text().startsWith('B'); });
    waitFor({"Beta.txt"});
    model.setFilter({});
    model.sort(DirectoryModel::Name, Qt::DescendingOrder);
    waitFor({"gamma.png", "Beta.txt", "alpha[1].txt", "zebra"});
    model.sort(DirectoryModel::Name, Qt::AscendingOrder);
    waitFor(original);
    Settings::setHideKnownExtensions(true);
    model.refreshDisplayNames();
    waitFor({"zebra", "alpha[1]", "Beta", "gamma"});
    model.setFilter(".TXT");
    waitFor({"alpha[1]", "Beta"});
    model.setFilter({});
    Settings::setHideKnownExtensions(false);
    model.refreshDisplayNames();
    waitFor(original);

    check(dir.rename("first/Beta.txt", "first/zz.txt"), "renaming file");
    waitFor({"zebra", "alpha[1].txt", "gamma.png", "zz.txt"});
    check(dir.remove("first/alpha[1].txt"), "removing file");
    waitFor({"zebra", "gamma.png", "zz.txt"});
    create("first/A.txt");
    waitFor({"zebra", "A.txt", "gamma.png", "zz.txt"});
    model.setUrl(QUrl::fromLocalFile(dir.filePath("second")));
    waitFor({"c.txt", "d.txt"});
}
