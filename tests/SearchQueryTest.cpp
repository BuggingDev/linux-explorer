#include "SearchQuery.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>

#include <iostream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using SearchQueryParser::parse;
    for (const char *input : {"size:>", "size:<", "size:=", "size:<=", "size:>=",
                              "size:1TBMB", "size:1e80GB", "kind:other"}) {
        const auto text = QString::fromLatin1(input);
        const auto query = parse(text);
        if (query.hasFilters() || query.term != text) {
            std::cerr << "Unexpected filter for " << input << '\n';
            return 1;
        }
    }

    QTemporaryDir dir;
    QFile file(dir.filePath(QStringLiteral("report.v2.TXT")));
    if (!dir.isValid() || !file.open(QIODevice::WriteOnly) || !file.resize(2048))
        return 1;
    file.close();

    const KFileItem item(QUrl::fromLocalFile(file.fileName()));
    // name:/filename: substrings, date ranges, and a quoted phrase that
    // stays one term of the AND the words already were
    const auto named = parse(QStringLiteral("name:PORT filename:report.v2"));
    const auto ranged = parse(QStringLiteral("date:2020-01-01..2999-01-01"));
    const auto open = parse(QStringLiteral("date:..2999-01-01"));
    const auto phrase = parse(QStringLiteral("\"quarterly report\" draft"));
    const auto badRange = parse(QStringLiteral("date:soon..later"));
    if (named.name != QStringLiteral("report.v2") || !named.matches(item, QDate::currentDate())
        || parse(QStringLiteral("name:absent")).matches(item, QDate::currentDate())
        || !ranged.hasFilters() || !ranged.matches(item, QDate::currentDate())
        || parse(QStringLiteral("date:2999-01-01..2999-12-31")).matches(item, QDate::currentDate())
        || !open.matches(item, QDate::currentDate())
        || phrase.term != QStringLiteral("quarterly report draft")
        || badRange.hasFilters() || badRange.term != QStringLiteral("date:soon..later")) {
        std::cerr << "Unexpected name/date/phrase parse\n";
        return 1;
    }

    const auto query = parse(QStringLiteral("report ext:.txt size:>1KB date:week draft"));
    const QDate today = QDate::currentDate();
    if (query.term != QStringLiteral("report draft") || !query.matches(item, today)
        || query.matches(item, today.addDays(8))
        || !parse(QStringLiteral("size:=2kB")).matches(item, today)
        || parse(QStringLiteral("size:>2048")).matches(item, today)
        || parse(QStringLiteral("size:<0")).matches(item, today)
        || parse(QStringLiteral("ext:png")).matches(item, today)) {
        std::cerr << "Unexpected search match\n";
        return 1;
    }
}
