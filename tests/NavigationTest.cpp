#include "AddressPath.h"
#include "TransferTargets.h"
#include "ViewPosition.h"

#include <QCoreApplication>
#include <QIODevice>
#include <QMap>

#include <pwd.h>
#include <unistd.h>

static void check(bool ok, const char *name)
{
    if (!ok)
        qFatal("Failed: %s", name);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto local = [](const QString &path) { return QUrl::fromLocalFile(path); };
    const auto folder = local("/home/user/Reports");
    const auto child = local("/home/user/Reports/April");
    const auto file = local("/home/user/Reports/Notes.txt");

    check(AddressPath::isWindows(AddressPath::unquote(R"(  "D:\My Files\Report.txt"  )")),
          "quoted Windows drive");
    check(AddressPath::isWindows(R"(\\wsl.localhost\Arch\home\user)"), "WSL UNC");
    check(!AddressPath::isWindows("https://example.com"), "preserve URL scheme");
    check(AddressPath::resolve(AddressPath::unquote(" 'April' "), folder) == child,
          "relative input uses current folder");
    check(AddressPath::resolve("/tmp/100% #1.txt", folder) == local("/tmp/100% #1.txt"),
          "literal filename punctuation");
    check(AddressPath::resolve("~/Documents", folder)
          == local(QDir::homePath() + "/Documents"), "home expansion");
    check(AddressPath::unquote("\"/home/a b\"/notes.txt") == "/home/a b/notes.txt",
          "quoted segment inside a path");
    check(AddressPath::unquote("Bob's notes.txt") == "Bob's notes.txt",
          "apostrophe is not a quote");
    if (::passwd *entry = ::getpwuid(::getuid())) {
        const QString me = QString::fromUtf8(entry->pw_name);
        check(AddressPath::resolve("~" + me + "/Documents", folder)
              == local(QString::fromUtf8(entry->pw_dir) + "/Documents"),
              "~user expansion");
    }
    check(AddressPath::resolve("~", folder) == local(QDir::homePath()), "bare ~");

    TransferTargets targets({child, file});
    check(!targets.accepts(folder) && !targets.accepts(child)
          && !targets.accepts(local("/home/user/Reports/April/Photos/")),
          "exclude source, current folder and descendants");
    check(targets.accepts(local("/home/user/Reports/April2"))
          && targets.accepts(local("/home/user")) && targets.accepts(local("/")),
          "allow sibling with same prefix, ancestor and root");
    check(!targets.accepts(QUrl("computer:///")) && !targets.accepts(QUrl("trash:/")),
          "exclude virtual locations");
    check(!TransferTargets({local("/tmp")}).accepts(local("/")), "root as source parent");

    QMap<int, ViewPosition> positions;
    positions.insert(2, {QStringLiteral("April"), {child, file}, 81, 202604});
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out << positions;
    QDataStream in(bytes);
    QMap<int, ViewPosition> restored;
    in >> restored;
    const auto page = restored.value(2);
    check(in.status() == QDataStream::Ok && page.selection == QList<QUrl>{child, file}
          && page.filter == "April" && page.scroll == 81 && page.month == 202604,
          "tab drag preserves browsing state");
}
