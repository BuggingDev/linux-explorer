// Shared by Kicker (Start and Win+F) and Run7 through the KRunner D-Bus protocol.
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QLocale>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

struct MatchResult {
    QString id, title, icon;
    int category;
    double relevance;
    QVariantMap properties;
};
struct Action { QString id, text, icon; };
Q_DECLARE_METATYPE(MatchResult)
Q_DECLARE_METATYPE(Action)

QDBusArgument &operator<<(QDBusArgument &a, const MatchResult &m)
{
    a.beginStructure();
    a << m.id << m.title << m.icon << m.category << m.relevance << m.properties;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, MatchResult &m)
{
    a.beginStructure();
    a >> m.id >> m.title >> m.icon >> m.category >> m.relevance >> m.properties;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const Action &m)
{
    a.beginStructure();
    a << m.id << m.text << m.icon;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, Action &m)
{
    a.beginStructure();
    a >> m.id >> m.text >> m.icon;
    a.endStructure();
    return a;
}

class LocalFiles final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.krunner1")
    QTimer idle;
    QElapsedTimer age;
    QSet<QString> files;
    QStringList roots;

    static bool document(const QFileInfo &f)
    {
        return f.isFile() && !f.isSymLink() && f.isReadable() && !f.isExecutable()
            && f.suffix().compare("desktop", Qt::CaseInsensitive) != 0;
    }

    void refresh()
    {
        files.clear();
        age.start();
        for (const auto &root : std::as_const(roots)) {
            // Bound work per root. Never follow symlinks, hidden trees or the whole home directory.
            const auto deadline = age.elapsed() + 120;
            QDirIterator it(root, QDir::Files | QDir::Readable | QDir::NoSymLinks,
                            QDirIterator::Subdirectories);
            int count = 0;
            while (count++ < 12000 && age.elapsed() < deadline && it.hasNext()) {
                it.next();
                if (document(it.fileInfo()))
                    files.insert(it.filePath());
            }
        }
    }

public:
    LocalFiles()
    {
        for (auto location : {QStandardPaths::DocumentsLocation, QStandardPaths::DesktopLocation,
                              QStandardPaths::DownloadLocation}) {
            const auto path = QStandardPaths::writableLocation(location);
            if (path.isEmpty() || !QFileInfo(path).isDir() || QFileInfo(path).isSymLink())
                continue;
            const auto root = QFileInfo(path).canonicalFilePath();
            if (!root.isEmpty() && root != "/" && root != QDir::homePath() && !roots.contains(root))
                roots.append(root);
        }
        idle.setSingleShot(true);
        connect(&idle, &QTimer::timeout, qApp, &QCoreApplication::quit);
        idle.start(120000);
    }

public slots:
    QList<Action> Actions() { return {}; }
    void Teardown() {}
    QList<MatchResult> Match(const QString &text)
    {
        idle.start();
        const QString term = text.trimmed().normalized(QString::NormalizationForm_C);
        QList<MatchResult> matches;
        if (term.size() < 3 || term.contains('/') || term.startsWith('>') || term.startsWith('='))
            return matches;
        if (!age.isValid() || age.elapsed() > 5000)
            refresh();
        const bool tr = QLocale().language() == QLocale::Turkish;
        for (const auto &path : std::as_const(files)) {
            const QFileInfo f(path);
            const auto name = f.fileName().normalized(QString::NormalizationForm_C);
            const auto pos = name.indexOf(term, 0, Qt::CaseInsensitive);
            if (pos < 0 || !document(f) || f.canonicalFilePath() != path)
                continue;
            const auto reason = tr ? QStringLiteral("Yerel · Dosya adı") : QStringLiteral("Local · File name");
            const auto label = reason + QStringLiteral(" · ") + f.absolutePath();
            const double score = name.size() == term.size() ? 1.0 : pos == 0 ? 0.94 : 0.82;
            matches.append({path, f.fileName(), QStringLiteral("text-x-generic"), 80, score,
                            {{"subtext", label}, {"category", reason},
                             {"urls", QStringList{QUrl::fromLocalFile(path).toString()}}}});
        }
        std::sort(matches.begin(), matches.end(), [](const auto &a, const auto &b) {
            return a.relevance == b.relevance ? a.id < b.id : a.relevance > b.relevance;
        });
        return matches.mid(0, 20);
    }

    void Run(const QString &id, const QString &action)
    {
        const QFileInfo file(id);
        if (!action.isEmpty() || !files.contains(id) || file.canonicalFilePath() != id || !document(file))
            return;
        QProcess::startDetached(QStringLiteral("xdg-open"), {id});
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<MatchResult>();
    qDBusRegisterMetaType<QList<MatchResult>>();
    qDBusRegisterMetaType<Action>();
    qDBusRegisterMetaType<QList<Action>>();
    LocalFiles runner;
    auto bus = QDBusConnection::sessionBus();
    bus.connect({}, "/org/freedesktop/DBus/Local", "org.freedesktop.DBus.Local",
                "Disconnected", &app, SLOT(quit()));
    if (!bus.registerObject("/runner", &runner, QDBusConnection::ExportAllSlots)
        || !bus.registerService("org.win7nux.LocalFiles"))
        return 1;
    return app.exec();
}

#include "LocalFilesRunner.moc"
