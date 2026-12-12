#pragma once

#include <QCoreApplication>
#include <QLocale>
#include <QString>

#include <cmath>

namespace Win7Format {

// A size as Windows 7 writes it (StrFormatByteSize): three significant
// digits, the digits past them dropped rather than rounded ("1340 -> 1.30 KB",
// "23506 -> 22.9 KB" in Microsoft's table), binary units named KB, MB, GB and
// TB, and plain bytes below 1 KB ("0 bytes free of 383 MB" in the Computer
// window). A figure that would need a fourth digit moves up a unit, so 1000 KB
// is written 0.97 MB.
inline QString byteSize(quint64 bytes)
{
    if (bytes == 1)
        return QCoreApplication::translate("Win7Format", "1 byte");
    // Windows prints the byte count with no thousands separator ("1023 bytes")
    if (bytes < 1024) {
        return QCoreApplication::translate("Win7Format", "%1 bytes")
            .arg(QString::number(bytes));
    }

    const QLocale locale;

    static const char *const units[] = {"KB", "MB", "GB", "TB", "PB", "EB"};
    constexpr int lastUnit = 5;

    double value = double(bytes) / 1024.0;
    int unit = 0;
    while (value >= 1000.0 && unit < lastUnit) {
        value /= 1024.0;
        ++unit;
    }

    const int decimals = value < 10.0 ? 2 : (value < 100.0 ? 1 : 0);
    const double scale = std::pow(10.0, decimals);
    // The small nudge keeps an exact figure such as 1.30 from flooring to 1.29
    // through binary rounding
    const double shown = std::floor(value * scale + 1e-6) / scale;

    return QStringLiteral("%1 %2").arg(locale.toString(shown, 'f', decimals),
                                       QLatin1String(units[unit]));
}

// The drive line of a tile, "15.5 GB free of 30.6 GB"
inline QString freeOf(quint64 available, quint64 total)
{
    return QCoreApplication::translate("Win7Format", "%1 free of %2")
        .arg(byteSize(available), byteSize(total));
}

} // namespace Win7Format
