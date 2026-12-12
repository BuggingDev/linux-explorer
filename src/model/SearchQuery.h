#pragma once

#include <KFileItem>

#include <QDate>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <limits>

// A typed search, split into the plain words the worker matches on and the
// Win7-style filters the window itself applies to whatever comes back:
//
//     report kind:image ext:png size:>2MB date:week name:report
//     date:2026-01-01..2026-02-01 "quarterly report"
//
// Everything before the first colon-shaped token is the term; the filters
// are recognised anywhere in the text, so "kind:image report" works too.
// Unrecognised key:value tokens stay part of the term rather than being
// dropped on the floor. A double-quoted stretch is one term however many
// spaces it holds, and the plain words are ANDed together as they always
// were.
struct SearchQuery {
    QString term;
    QString extension;    // lower case, no dot; empty for none
    QString kind;         // image, audio, video, document or folder; empty for any
    QString name;         // name: / filename: substring, empty for any
    qint64 minSize = -1;  // bytes, honouring > >= < <= = as typed
    qint64 maxSize = -1;
    int modifiedDays = -1;  // modified within this many days; 0 is today only
    QDate earliest;         // date:d1..d2 bounds, either may be open
    QDate latest;

    bool hasFilters() const
    {
        return !extension.isEmpty() || !kind.isEmpty() || !name.isEmpty()
            || minSize >= 0 || maxSize >= 0 || modifiedDays >= 0
            || earliest.isValid() || latest.isValid();
    }

    bool isEmpty() const { return term.isEmpty() && !hasFilters(); }

    bool matches(const KFileItem &item, const QDate &today) const
    {
        if (!extension.isEmpty()) {
            if (item.isDir())
                return false;
            const QString name = item.name();
            const auto dot = name.lastIndexOf(QLatin1Char('.'));
            if (dot < 0 || QStringView(name).mid(dot + 1).compare(extension, Qt::CaseInsensitive) != 0)
                return false;
        }

        // Size and date are in the listing. MIME detection can open the file.
        if (minSize >= 0 && item.size() < minSize)
            return false;
        if (maxSize >= 0 && item.size() > maxSize)
            return false;
        if (modifiedDays >= 0) {
            const QDate when = item.time(KFileItem::ModificationTime).date();
            if (!when.isValid())
                return false;
            const int days = when.daysTo(today);
            if (days < 0 || days > modifiedDays)
                return false;
        }
        if (earliest.isValid() || latest.isValid()) {
            const QDate when = item.time(KFileItem::ModificationTime).date();
            if (!when.isValid())
                return false;
            if (earliest.isValid() && when < earliest)
                return false;
            if (latest.isValid() && when > latest)
                return false;
        }
        if (!name.isEmpty() && !item.name().contains(name, Qt::CaseInsensitive))
            return false;

        if (!kind.isEmpty()) {
            if (kind == QLatin1String("folder")) {
                if (!item.isDir())
                    return false;
            } else if (item.isDir()) {
                return false;
            } else if (kind == QLatin1String("document")) {
                static const QStringList documentTypes = {
                    QStringLiteral("application/pdf"),
                    QStringLiteral("application/msword"),
                    QStringLiteral("application/rtf"),
                    QStringLiteral("application/epub+zip"),
                };
                const QString mime = item.mimetype();
                const bool office = mime.startsWith(QLatin1String("application/vnd."))
                    || mime.startsWith(QLatin1String("application/vnd.ms"));
                if (!mime.startsWith(QLatin1String("text/"))
                    && !office && !documentTypes.contains(mime))
                    return false;
            } else {
                const QString prefix = kind == QLatin1String("image")
                    ? QStringLiteral("image/")
                    : kind == QLatin1String("audio") ? QStringLiteral("audio/")
                                                     : QStringLiteral("video/");
                if (!item.mimetype().startsWith(prefix))
                    return false;
            }
        }

        return true;
    }
};

namespace SearchQueryParser {

// "10MB", "2kb", "3GB", "512" into bytes, -1 when it does not parse
inline qint64 parseSize(const QString &text)
{
    QString number = text;
    qint64 factor = 1;
    const auto stripUnit = [&number, &factor](const char *unit, qint64 bytes) {
        if (number.endsWith(QLatin1String(unit), Qt::CaseInsensitive)) {
            number.chop(qstrlen(unit));
            factor = bytes;
            return true;
        }
        return false;
    };
    // Longest first so "KB" is not eaten by the "B" case
    if (!stripUnit("KB", 1024) && !stripUnit("MB", 1024 * 1024)
        && !stripUnit("GB", 1024ll * 1024 * 1024)
        && !stripUnit("TB", 1024ll * 1024 * 1024 * 1024))
        stripUnit("B", 1);

    bool ok = false;
    const double bytes = number.toDouble(&ok) * double(factor);
    return ok && bytes >= 0 && bytes < double(std::numeric_limits<qint64>::max())
        ? qint64(bytes) : -1;
}

// Splits on spaces outside double quotes, so a quoted phrase stays one
// token with its spaces kept and its quotes dropped
inline QStringList tokenize(const QString &text)
{
    QStringList tokens;
    QString current;
    bool quoted = false;
    for (const QChar ch : text) {
        if (ch == QLatin1Char('"')) {
            quoted = !quoted;
            continue;
        }
        if (!quoted && ch.isSpace()) {
            if (!current.isEmpty()) {
                tokens << current;
                current.clear();
            }
            continue;
        }
        current += ch;
    }
    if (!current.isEmpty())
        tokens << current;
    return tokens;
}

inline SearchQuery parse(const QString &text)
{
    SearchQuery query;
    QStringList words;

    const QStringList tokens = tokenize(text);
    for (const QString &token : tokens) {
        const int colon = token.indexOf(QLatin1Char(':'));
        if (colon <= 0) {
            words << token;
            continue;
        }
        const QString key = token.left(colon).toLower();
        QString value = token.mid(colon + 1);

        if (key == QLatin1String("name") || key == QLatin1String("filename")) {
            if (!value.isEmpty())
                query.name = value;
            else
                words << token;
        } else if (key == QLatin1String("ext") || key == QLatin1String("type")) {
            if (value.startsWith(QLatin1Char('.')))
                value.remove(0, 1);
            if (!value.isEmpty())
                query.extension = value.toLower();
        } else if (key == QLatin1String("kind")) {
            value = value.toLower();
            if (value == QLatin1String("doc"))
                value = QStringLiteral("document");
            if (value == QLatin1String("folders"))
                value = QStringLiteral("folder");
            if (value == QLatin1String("image") || value == QLatin1String("audio")
                || value == QLatin1String("video") || value == QLatin1String("document")
                || value == QLatin1String("folder"))
                query.kind = value;
            else
                words << token;
        } else if (key == QLatin1String("size")) {
            QString comparison;
            if (value.startsWith(QLatin1String(">=")) || value.startsWith(QLatin1String("<="))
                || value.startsWith(QLatin1Char('>')) || value.startsWith(QLatin1Char('<'))
                || value.startsWith(QLatin1Char('='))) {
                const int opLength = value.size() > 1 && value.at(1) == QLatin1Char('=') ? 2 : 1;
                comparison = value.left(opLength);
                value = value.mid(opLength);
            }
            const qint64 bytes = parseSize(value);
            if (bytes < 0) {
                words << token;
                continue;
            }
            if (comparison == QLatin1String("<") && bytes == 0) {
                // -1 is the sentinel for an absent limit. No size is below zero.
                query.minSize = 1;
                query.maxSize = 0;
            } else if (comparison == QLatin1String("<"))
                query.maxSize = bytes - 1;
            else if (comparison == QLatin1String("<=") || comparison == QLatin1String("="))
                query.maxSize = bytes;
            else
                query.minSize = bytes;
            if (comparison == QLatin1String(">"))
                query.minSize = bytes + 1;
            if (comparison == QLatin1String("="))
                query.minSize = bytes;
        } else if (key == QLatin1String("date")) {
            value = value.toLower();
            // A range, date:2026-01-01..2026-02-01, either end open:
            // date:..2026-02-01 or date:2026-01-01..
            if (value.contains(QLatin1String(".."))) {
                const QStringList bounds = value.split(QLatin1String(".."));
                const QDate first = bounds.at(0).isEmpty()
                    ? QDate() : QDate::fromString(bounds.at(0), Qt::ISODate);
                const QDate second = bounds.size() > 1 && !bounds.at(1).isEmpty()
                    ? QDate::fromString(bounds.at(1), Qt::ISODate) : QDate();
                const bool bad = bounds.size() != 2
                    || (!bounds.at(0).isEmpty() && !first.isValid())
                    || (bounds.size() > 1 && !bounds.at(1).isEmpty() && !second.isValid())
                    || (!first.isValid() && !second.isValid());
                if (bad) {
                    words << token;
                } else {
                    query.earliest = first;
                    query.latest = second;
                }
                continue;
            }
            int days = -1;
            if (value == QLatin1String("today"))
                days = 0;
            else if (value == QLatin1String("yesterday"))
                days = 1;
            else if (value == QLatin1String("week"))
                days = 7;
            else if (value == QLatin1String("month"))
                days = 31;
            else if (value == QLatin1String("year"))
                days = 366;
            else if (value.endsWith(QLatin1Char('d'))) {
                bool ok = false;
                const int parsed = value.left(value.length() - 1).toInt(&ok);
                if (ok && parsed >= 0)
                    days = parsed;
            }
            if (days >= 0)
                query.modifiedDays = days;
            else
                words << token;
        } else {
            words << token;
        }
    }

    query.term = words.join(QLatin1Char(' '));
    return query;
}

} // namespace SearchQueryParser
