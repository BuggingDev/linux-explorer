#include "RunDialog.h"

#include "Locations.h"
#include "MessageBoxes.h"
#include "aero/icons.h"
#include "aero/taskdialog.h"
#include "aero/text.h"

#include <KApplicationTrader>
#include <KIO/ApplicationLauncherJob>
#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <KProtocolInfo>
#include <KService>
#include <KShell>

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

namespace RunDialog {

namespace {

// Explorer has no translation catalogue, so the box carries its own two
// languages and picks by the session's locale
QString text(const char *english, const char *turkish)
{
    static const bool tr = QLocale().language() == QLocale::Turkish;
    return QString::fromUtf8(tr ? turkish : english);
}

QString title() { return text("Run", "Çalıştır"); }

// Most recent first, kept in Explorer's own settings so each user has theirs
const QString kHistoryKey = QStringLiteral("Run/history");
constexpr int kHistoryLength = 26;

QStringList history()
{
    return QSettings().value(kHistoryKey).toStringList();
}

void remember(const QString &line)
{
    QStringList list = history();
    list.removeAll(line);
    list.prepend(line);
    while (list.size() > kHistoryLength)
        list.removeLast();
    QSettings settings;
    settings.setValue(kHistoryKey, list);
}

QString expandHome(const QString &path)
{
    if (path == QLatin1String("~"))
        return QDir::homePath();
    if (path.startsWith(QLatin1String("~/")))
        return QDir::homePath() + path.mid(1);
    return path;
}

// A whole line in quotes is one path, as Browse puts it when it has spaces
QString unquoted(const QString &line)
{
    if (line.size() >= 2 && line.startsWith(QLatin1Char('"'))
        && line.endsWith(QLatin1Char('"')) && line.count(QLatin1Char('"')) == 2)
        return line.mid(1, line.size() - 2);
    return line;
}

bool startDetached(const QString &program, const QStringList &arguments)
{
    return QProcess::startDetached(program, arguments, QDir::homePath());
}

bool startExplorer(const QStringList &arguments)
{
    return startDetached(QCoreApplication::applicationFilePath(), arguments);
}

// A web address or anything else with a scheme KIO can open; Explorer's own
// locations go to Explorer, as typing them in its address bar would
bool isAddress(const QString &line, QUrl *url)
{
    if (line.contains(QLatin1Char(' ')))
        return false;
    if (line.startsWith(QLatin1String("www."), Qt::CaseInsensitive)) {
        *url = QUrl::fromUserInput(line);
        return url->isValid();
    }
    const QUrl parsed(line, QUrl::StrictMode);
    const QString scheme = parsed.scheme().toLower();
    // One letter would be a drive, and a bare word has no scheme at all
    if (!parsed.isValid() || scheme.size() < 2)
        return false;
    if (scheme != QLatin1String("mailto") && !line.contains(QLatin1String("://"))
        && !KProtocolInfo::isKnownProtocol(scheme))
        return false;
    *url = parsed;
    return true;
}

class RunBox : public Aero::TaskDialog {
public:
    RunBox()
        : Aero::TaskDialog(nullptr, title())
    {
        setModal(false);
        setWindowIcon(icon());

        auto *intro = new QHBoxLayout;
        intro->setSpacing(12);
        auto *iconLabel = new QLabel;
        iconLabel->setStyleSheet(QStringLiteral("background: transparent;"));
        iconLabel->setPixmap(icon().pixmap(32, 32));
        intro->addWidget(iconLabel, 0, Qt::AlignTop);
        QLabel *line = Aero::bodyLabel(
            text("Start a program, or open a folder, a file or a web page, "
                 "by typing its name or address.",
                 "Adını ya da adresini yazarak bir program başlat; bir klasörü, "
                 "dosyayı ya da web sayfasını aç."));
        line->setTextFormat(Qt::PlainText);
        line->setWordWrap(true);
        intro->addWidget(line, 1);
        contentLayout()->addLayout(intro);

        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        auto *openLabel = Aero::bodyLabel(text("&Open:", "&Aç:"));
        row->addWidget(openLabel);
        m_open = new QComboBox;
        m_open->setEditable(true);
        m_open->setInsertPolicy(QComboBox::NoInsert);
        m_open->setMaxVisibleItems(kHistoryLength);
        m_open->addItems(history());
        openLabel->setBuddy(m_open);
        row->addWidget(m_open, 1);
        contentLayout()->addLayout(row);

        m_ok = addButton(text("OK", "Tamam"));
        m_ok->setDefault(true);
        QPushButton *cancel = addButton(text("Cancel", "İptal"));
        QPushButton *browse = addButton(text("&Browse...", "&Gözat..."));

        connect(m_ok, &QPushButton::clicked, this, &RunBox::submit);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(browse, &QPushButton::clicked, this, &RunBox::browse);
        connect(m_open, &QComboBox::editTextChanged, this, [this](const QString &t) {
            m_ok->setEnabled(!t.trimmed().isEmpty());
        });

        // The last line run, ready to run again or to type over
        m_open->setEditText(history().value(0));
        m_ok->setEnabled(!m_open->currentText().trimmed().isEmpty());
        m_open->lineEdit()->selectAll();
        m_open->setFocus();

        lockSize(410);
    }

private:
    static QIcon icon()
    {
        return Aero::themeIcon({"system-run", "application-x-executable"});
    }

    void browse()
    {
        const QString file = QFileDialog::getOpenFileName(this, text("Browse", "Gözat"),
                                                          QDir::homePath());
        if (file.isEmpty())
            return;
        m_open->setEditText(file.contains(QLatin1Char(' '))
                                ? QLatin1Char('"') + file + QLatin1Char('"')
                                : file);
        m_open->setFocus();
    }

    void submit()
    {
        const QString line = m_open->currentText().trimmed();
        if (line.isEmpty() || m_busy)
            return;
        m_busy = true;
        if (!launch(line)) {
            m_busy = false;
            MessageBoxes::showError(
                this, line,
                text("Nothing called “%1” was found: no program, folder, file "
                     "or web address goes by that name.",
                     "“%1” adında bir program, klasör, dosya ya da web adresi "
                     "bulunamadı.").arg(line),
                text("Check the name for typing mistakes and try again.",
                     "Adda yazım yanlışı olup olmadığına bakıp yeniden dene."));
            m_open->lineEdit()->selectAll();
            m_open->setFocus();
            return;
        }
        remember(line);
        hide();
        if (m_jobs == 0)
            qApp->quit();
    }

    // The box goes once a job is started, and the process with it once every
    // job has its answer, an error included
    void watch(KJob *job)
    {
        ++m_jobs;
        connect(job, &KJob::result, this, [this](KJob *done) {
            if (done->error() && done->error() != KIO::ERR_USER_CANCELED)
                MessageBoxes::showError(nullptr, title(), done->errorString());
            if (--m_jobs == 0)
                qApp->quit();
        });
        job->start();
    }

    void openUrl(const QUrl &url)
    {
        auto *job = new KIO::OpenUrlJob(url);
        job->setUiDelegate(KIO::createDefaultJobUiDelegate(
            KJobUiDelegate::AutoHandlingDisabled, nullptr));
        job->setRunExecutables(true);
        watch(job);
    }

    void launchService(const KService::Ptr &service, const QList<QUrl> &urls)
    {
        auto *job = service ? new KIO::ApplicationLauncherJob(service)
                            : new KIO::ApplicationLauncherJob();
        job->setUrls(urls);
        job->setUiDelegate(KIO::createDefaultJobUiDelegate(
            KJobUiDelegate::AutoHandlingDisabled, nullptr));
        watch(job);
    }

    static QList<QUrl> urlsOf(const QStringList &arguments)
    {
        QList<QUrl> urls;
        for (const QString &a : arguments)
            urls.append(QUrl::fromUserInput(expandHome(a), QDir::homePath(),
                                            QUrl::AssumeLocalFile));
        return urls;
    }

    // The short names a Windows user types, mapped to what stands in for them
    bool launchAlias(const QStringList &arguments)
    {
        QString name = arguments.first().toLower();
        if (name.endsWith(QLatin1String(".exe")))
            name.chop(4);
        const QStringList rest = arguments.mid(1);

        if (name == QLatin1String("cmd")) {
            if (const KService::Ptr cmd = KService::serviceByDesktopName(
                    QStringLiteral("win7nux-cmd"))) {
                launchService(cmd, {});
                return true;
            }
            return startDetached(QStringLiteral("konsole"),
                                 {QStringLiteral("--profile"),
                                  QStringLiteral("CommandPrompt")});
        }
        if (name == QLatin1String("control"))
            return startExplorer({QStringLiteral("--control-panel")});
        if (name == QLatin1String("explorer"))
            return startExplorer(rest);
        if (name == QLatin1String("taskmgr")) {
            const QString taskmgr = QStandardPaths::findExecutable(name);
            return !taskmgr.isEmpty() && startDetached(taskmgr, rest);
        }
        if (name == QLatin1String("notepad")) {
            // With no editor chosen, KDE asks which one to use
            launchService(KApplicationTrader::preferredService(
                              QStringLiteral("text/plain")),
                          urlsOf(rest));
            return true;
        }
        return false;
    }

    // Started, or at least on its way; false when nothing goes by that name
    bool launch(const QString &line)
    {
        KShell::Errors error = KShell::NoError;
        const QStringList arguments =
            KShell::splitArgs(line, KShell::TildeExpand | KShell::AbortOnMeta, &error);
        if (error == KShell::NoError && !arguments.isEmpty()
            && launchAlias(arguments))
            return true;

        QUrl url;
        if (isAddress(line, &url)) {
            if (Locations::isControlPanel(url) || Locations::isComputer(url))
                return startExplorer({url.toString()});
            openUrl(url);
            return true;
        }

        // An absolute path first, then a program, then something in the home
        // folder, which is where a relative name starts from here
        const QString path = expandHome(unquoted(line));
        if (QDir::isAbsolutePath(path) && openPath(path))
            return true;

        if (error == KShell::NoError && !arguments.isEmpty()) {
            const QString program = QStandardPaths::findExecutable(arguments.first());
            if (!program.isEmpty())
                return startDetached(program, arguments.mid(1));
        } else if (error == KShell::FoundMeta) {
            // Pipes, redirections and the like are left to a shell, as long
            // as the first word is a program there is
            const QStringList words = KShell::splitArgs(line, KShell::TildeExpand);
            if (!words.isEmpty() && !QStandardPaths::findExecutable(words.first()).isEmpty())
                return startDetached(QStringLiteral("/bin/sh"),
                                     {QStringLiteral("-c"), line});
        }

        return !QDir::isAbsolutePath(path)
            && openPath(QDir::home().absoluteFilePath(path));
    }

    bool openPath(const QString &path)
    {
        const QFileInfo info(path);
        if (!info.exists())
            return false;
        if (info.isDir())
            return startExplorer({info.absoluteFilePath()});
        openUrl(QUrl::fromLocalFile(info.absoluteFilePath()));
        return true;
    }

    QComboBox *m_open = nullptr;
    QPushButton *m_ok = nullptr;
    bool m_busy = false;
    int m_jobs = 0;
};

} // namespace

int exec()
{
    // Hidden while what it started gets going, which must not end the process
    QApplication::setQuitOnLastWindowClosed(false);
    auto *box = new RunBox;
    QObject::connect(box, &QDialog::rejected, qApp, &QCoreApplication::quit);
    box->show();
    return qApp->exec();
}

} // namespace RunDialog
