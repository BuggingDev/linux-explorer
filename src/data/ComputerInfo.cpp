#include "ComputerInfo.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSysInfo>

#include <cmath>

namespace {

// /proc files report a size of 0, so they are read whole rather than by line
QString readWhole(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    return QString::fromUtf8(file.readAll());
}

QString cpuInfoField(const QString &text, const QString &key)
{
    const QList<QStringView> lines = QStringView(text).split(u'\n');
    for (const QStringView &line : lines) {
        const qsizetype colon = line.indexOf(u':');
        if (colon < 0)
            continue;
        if (line.left(colon).trimmed() == key)
            return line.mid(colon + 1).trimmed().toString();
    }
    return QString();
}

quint64 onlineMemoryBlocks()
{
    const QString base = QStringLiteral("/sys/devices/system/memory");
    bool ok = false;
    const quint64 blockSize =
        readWhole(base + QStringLiteral("/block_size_bytes")).trimmed().toULongLong(&ok, 16);
    if (!ok || blockSize == 0)
        return 0;

    quint64 total = 0;
    const QStringList blocks =
        QDir(base).entryList({QStringLiteral("memory*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &block : blocks) {
        if (readWhole(base + QLatin1Char('/') + block + QStringLiteral("/state")).trimmed()
            == QLatin1String("online")) {
            total += blockSize;
        }
    }
    return total;
}

// Without memory blocks, the usable memory rounded up to the next whole GiB,
// which is what the firmware and kernel reservations usually take it below
quint64 roundedMemTotal()
{
    const QString text = readWhole(QStringLiteral("/proc/meminfo"));
    static const QRegularExpression pattern(QStringLiteral("^MemTotal:\\s+(\\d+)\\s+kB"),
                                            QRegularExpression::MultilineOption);
    const QRegularExpressionMatch match = pattern.match(text);
    if (!match.hasMatch())
        return 0;

    const double gib = match.captured(1).toDouble() / (1024.0 * 1024.0);
    return quint64(std::ceil(gib)) * 1024ull * 1024ull * 1024ull;
}

} // namespace

namespace ComputerInfo {

QString name()
{
    return QSysInfo::machineHostName();
}

QString workgroup()
{
    static const QString value = [] {
        // The [global] section's "workgroup = NAME", ignoring comments
        const QString text = readWhole(QStringLiteral("/etc/samba/smb.conf"));
        bool inGlobal = false;
        const QList<QStringView> lines = QStringView(text).split(u'\n');
        for (QStringView line : lines) {
            line = line.trimmed();
            if (line.isEmpty() || line.startsWith(u'#') || line.startsWith(u';'))
                continue;
            if (line.startsWith(u'[')) {
                inGlobal = line.compare(u"[global]", Qt::CaseInsensitive) == 0;
                continue;
            }
            const qsizetype equals = line.indexOf(u'=');
            if (!inGlobal || equals < 0)
                continue;
            if (line.left(equals).trimmed().compare(u"workgroup", Qt::CaseInsensitive) == 0) {
                const QString name = line.mid(equals + 1).trimmed().toString();
                if (!name.isEmpty())
                    return name;
            }
        }
        return QStringLiteral("WORKGROUP");
    }();
    return value;
}

QString processor()
{
    static const QString value = [] {
        const QString text = readWhole(QStringLiteral("/proc/cpuinfo"));
        // x86 names the model; Arm and others name the board or the core
        for (const char *key : {"model name", "Hardware", "Processor", "cpu model", "cpu"}) {
            const QString field = cpuInfoField(text, QString::fromLatin1(key));
            if (!field.isEmpty())
                return field;
        }
        return QSysInfo::currentCpuArchitecture();
    }();
    return value;
}

quint64 installedMemory()
{
    static const quint64 value = [] {
        const quint64 blocks = onlineMemoryBlocks();
        return blocks > 0 ? blocks : roundedMemTotal();
    }();
    return value;
}

} // namespace ComputerInfo
