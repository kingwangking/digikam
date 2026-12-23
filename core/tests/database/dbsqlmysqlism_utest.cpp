/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-09
 * Description : Guard against MySQL-specific SQL constructs in sources
 *               and PostgreSQL reserved words in the schema
 *
 * SPDX-FileCopyrightText: 2026 by Alexander Shishenko <alex at shishenko dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

// Qt includes

#include <QTest>
#include <QDir>
#include <QFile>
#include <QDirIterator>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QXmlStreamReader>

#ifndef DIGIKAM_SOURCE_DIR
#   define DIGIKAM_SOURCE_DIR ""
#endif
#ifndef DIGIKAM_DBCONFIG_XML_SOURCE
#   define DIGIKAM_DBCONFIG_XML_SOURCE ""
#endif

namespace
{

/// Files whose MySQL-isms are intentional and must not be flagged.

const char* const s_mysqlismAllowlist[] =
{
    // MySQL syntax snippets rendered as help text in the database
    // setup widget (CREATE DATABASE `...`, GRANT ... ON `...`.*).
    "core/libs/database/utils/widgets/dbsettingswidget.cpp"
};

bool isAllowlisted(const QString& relativePath)
{
    for (const char* const entry : s_mysqlismAllowlist)
    {
        if (relativePath == QLatin1String(entry))
        {
            return true;
        }
    }

    return false;
}

/**
 * Reports backticks appearing inside string or character literals,
 * the shape of the facedb_identity.cpp regression: identifiers quoted
 * with MySQL backticks in execSql() strings. Backticks in comments
 * (prose such as `REPLACE INTO`) do not reach any SQL engine and are
 * ignored, as are backticks in allowlisted files.
 *
 * The lexer is deliberately minimal: it walks the source once and
 * tracks line/block comments, double-quoted strings (with "" adjacent
 * literal concatenation), single-quoted characters, and raw strings
 * R"(...)". Unknown constructs degrade to over- or under-reporting at
 * worst one backtick, which a human resolves when the test fails.
 */

QStringList backticksInLiterals(const QString& source)
{
    QStringList hits;

    const QChar backtick = QLatin1Char('`');
    const int size       = source.size();
    int line             = 1;
    int i                = 0;
    enum State
    {
        Code,
        LineComment,
        BlockComment,
        DoubleQuoted,
        SingleQuoted
    };
    State state = Code;

    while (i < size)
    {
        const QChar c    = source.at(i);
        const QChar next = (i + 1 < size) ? source.at(i + 1) : QChar();

        if (c == QLatin1Char('\n'))
        {
            ++line;

            if (state == LineComment)
            {
                state = Code;
            }

            ++i;
            continue;
        }

        switch (state)
        {
            case Code:
            {
                if (c == QLatin1Char('/') && next == QLatin1Char('/'))
                {
                    state = LineComment;
                    ++i;
                }
                else if (c == QLatin1Char('/') && next == QLatin1Char('*'))
                {
                    state = BlockComment;
                    ++i;
                }
                else if (c == QLatin1Char('"'))
                {
                    // Raw string literal R"delim( ... )delim": skip to
                    // the closing delimiter, it cannot contain escapes
                    // and quotes inside are data, not delimiters.

                    int j = i - 1;

                    while ((j >= 0) && (source.at(j).isSpace() ||
                                        source.at(j) == QLatin1Char('L') ||
                                        source.at(j) == QLatin1Char('u') ||
                                        source.at(j) == QLatin1Char('U') ||
                                        source.at(j) == QLatin1Char('R') ||
                                        source.at(j) == QLatin1Char('8')))
                    {
                        --j;
                    }

                    if ((j >= 0) && (source.at(j) == QLatin1Char('R')))
                    {
                        const int open = source.indexOf(QLatin1Char('('), i);

                        if (open > i)
                        {
                            const QString delim = source.mid(i + 1, open - i - 1);
                            const QString close = QLatin1Char(')') + delim + QLatin1Char('"');
                            const int end       = source.indexOf(close, open);

                            if (end < 0)
                            {
                                state = Code;   // Unterminated: let it go.
                                ++i;
                            }
                            else
                            {
                                for (int k = i ; k <= end ; ++k)
                                {
                                    if (source.at(k) == QLatin1Char('\n'))
                                    {
                                        ++line;
                                    }
                                }

                                i = end + close.size();
                            }

                            break;
                        }
                    }

                    state = DoubleQuoted;
                }
                else if (c == QLatin1Char('\''))
                {
                    state = SingleQuoted;
                }
                else if (c == backtick)
                {
                    hits << QString::fromLatin1("line %1").arg(line);
                }

                ++i;
                break;
            }

            case LineComment:
            case BlockComment:
            {
                if ((state == BlockComment) &&
                    (c == QLatin1Char('*') && next == QLatin1Char('/')))
                {
                    state = Code;
                    ++i;
                }

                ++i;
                break;
            }

            case DoubleQuoted:
            {
                if (c == QLatin1Char('\\'))
                {
                    ++i;                        // Skip the escaped character.
                }
                else if (c == QLatin1Char('"'))
                {
                    // Adjacent string literal concatenation "a" "b" or
                    // macro-split "a" "b": stay in DoubleQuoted only if
                    // the next non-space code token opens another quote;
                    // otherwise return to Code.

                    int j = i + 1;

                    while ((j < size) && source.at(j).isSpace())
                    {
                        ++j;
                    }

                    state = ((j < size) && (source.at(j) == QLatin1Char('"')))
                                ? DoubleQuoted : Code;
                }
                else if (c == backtick)
                {
                    hits << QString::fromLatin1("line %1").arg(line);
                }

                ++i;
                break;
            }

            case SingleQuoted:
            {
                if (c == QLatin1Char('\\'))
                {
                    ++i;
                }
                else if (c == QLatin1Char('\''))
                {
                    state = Code;
                }
                else if (c == backtick)
                {
                    hits << QString::fromLatin1("line %1").arg(line);
                }

                ++i;
                break;
            }
        }
    }

    return hits;
}

/// MySQL-only upsert and table-option constructs seen in real code.

const char* const s_mysqlPatterns[] =
{
    "ON DUPLICATE KEY",
    "ENGINE=InnoDB",
    "ENGINE=MyISAM",
    "ENGINE = InnoDB",
    "ENGINE = MyISAM",
    "ENGINE=Aria",
    "INSERT DELAYED",
    "LOW_PRIORITY"
};

/// PostgreSQL reserved words that digiKam schema identifiers could
/// plausibly collide with. The full SQL:2016 list is longer, but the
/// shipped schema uses ordinary domain names; this list covers the
/// realistic regressions (the SIMILAR constraint name bug among them).

const char* const s_pgReservedWords[] =
{
    "ALL", "ANALYSE", "ANALYZE", "AND", "ANY", "ARRAY", "AS", "ASC",
    "ASYMMETRIC", "BOTH", "CASE", "CHECK", "CREATE", "CURRENT_CATALOG",
    "CURRENT_DATE", "CURRENT_ROLE", "CURRENT_TIME", "CURRENT_TIMESTAMP",
    "CURRENT_USER", "DEFAULT", "DEFERRABLE", "DESC", "DISTINCT", "DO",
    "ELSE", "END", "EXCEPT", "FALSE", "FETCH", "FOR", "FOREIGN", "FROM",
    "GRANT", "GROUP", "HAVING", "IN", "INITIALLY", "INTERSECT", "INTO",
    "LATERAL", "LEADING", "LIMIT", "LOCALTIME", "LOCALTIMESTAMP", "NOT",
    "NULL", "OFFSET", "ON", "ONLY", "OR", "ORDER", "PLACING", "PRIMARY",
    "REFERENCES", "RETURNING", "SELECT", "SESSION_USER", "SIMILAR",
    "SOME", "SYMMETRIC", "TABLE", "THEN", "TO", "TRAILING", "TRUE",
    "UNION", "UNIQUE", "USER", "USING", "VARIADIC", "WHEN", "WHERE",
    "WINDOW", "WITH"
};

} // anonymous namespace

class DbSqlMysqlismTest : public QObject
{
    Q_OBJECT

public:

    explicit DbSqlMysqlismTest(QObject* const parent = nullptr)
        : QObject(parent)
    {
    }

private Q_SLOTS:

    /// No MySQL-specific SQL inside string literals under
    /// core/libs/database and core/libs/facesengine. The schema SQL
    /// that used to hide the two !473 regressions (backticked
    /// identifiers in facedb_identity.cpp, CONSTRAINT Similar) lives
    /// here; dbconfig.xml.cmake.in is covered by pgReservedWordsInSchema
    /// below.

    void noMysqlismsInSources()
    {
        const QStringList dirs =
        {
            QLatin1String(DIGIKAM_SOURCE_DIR) + QLatin1String("/core/libs/database"),
            QLatin1String(DIGIKAM_SOURCE_DIR) + QLatin1String("/core/libs/facesengine")
        };

        const QStringList suffixes =
        {
            QLatin1String("*.cpp"),
            QLatin1String("*.h"),
            QLatin1String("*.hpp")
        };

        QStringList problems;

        for (const QString& dir : dirs)
        {
            QDirIterator it(dir, suffixes, QDir::Files,
                            QDirIterator::Subdirectories);

            while (it.hasNext())
            {
                const QString path = it.next();

                QString relative = path;

                const QString prefix = QLatin1String(DIGIKAM_SOURCE_DIR) + QLatin1Char('/');

                if (relative.startsWith(prefix))
                {
                    relative.remove(0, prefix.size());
                }

                if (isAllowlisted(relative))
                {
                    continue;
                }

                QFile file(path);

                if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                {
                    problems << relative + QLatin1String(": cannot open");

                    continue;
                }

                const QString source = QString::fromUtf8(file.readAll());

                const QStringList backticks = backticksInLiterals(source);

                if (!backticks.isEmpty())
                {
                    problems << relative + QLatin1String(": MySQL backtick in string literal (")
                             + backticks.join(QLatin1String(", ")) + QLatin1Char(')');
                }

                for (const char* const pattern : s_mysqlPatterns)
                {
                    int from = 0;
                    int line = 1;

                    const QString needle = QLatin1String(pattern);

                    while (true)
                    {
                        const int pos = source.indexOf(needle, from);

                        if (pos < 0)
                        {
                            break;
                        }

                        line = 1 + source.left(pos).count(QLatin1Char('\n'));
                        problems << relative + QString::fromLatin1(":%1: MySQL-ism \"%2\"")
                                        .arg(line).arg(needle);
                        from = pos + needle.size();
                    }
                }
            }
        }

        QVERIFY2(problems.isEmpty(),
                 qPrintable(QLatin1String("MySQL-specific SQL constructs found:\n  ")
                            + problems.join(QLatin1String("\n  "))));
    }

    /// No PostgreSQL reserved word used as a bare table, column or
    /// constraint identifier in the QPSQL schema block of dbconfig.xml.

    void pgReservedWordsInSchema()
    {
        QSet<QString> reserved;

        for (const char* const word : s_pgReservedWords)
        {
            reserved.insert(QLatin1String(word));
        }

        QFile file(QLatin1String(DIGIKAM_DBCONFIG_XML_SOURCE));

        QVERIFY2(file.open(QIODevice::ReadOnly | QIODevice::Text),
                 qPrintable(QLatin1String("Cannot open dbconfig XML source: ")
                            + QLatin1String(DIGIKAM_DBCONFIG_XML_SOURCE)));

        QXmlStreamReader reader(&file);
        bool inPsql = false;

        QStringList problems;

        while (!reader.atEnd())
        {
            reader.readNext();

            if (reader.isStartElement())
            {
                if (reader.name() == QLatin1String("database"))
                {
                    inPsql = (reader.attributes().value(QLatin1String("name"))
                                == QLatin1String("QPSQL"));
                }
                else if (inPsql && (reader.name() == QLatin1String("statement")))
                {
                    const QString sql =
                        reader.attributes().value(QLatin1String("mode")).toString();
                    Q_UNUSED(sql);

                    const QString text = reader.readElementText();

                    // Identifiers of interest: the table name after
                    // CREATE TABLE, the constraint name after CONSTRAINT
                    // (including ADD CONSTRAINT), and the table name in
                    // CREATE [UNIQUE] INDEX ... ON. All unquoted in the
                    // schema; keywords like ON DELETE or SELECT ... FROM
                    // are not identifier positions and must not match.

                    static const QRegularExpression re(
                        QLatin1String(
                            "(?:CREATE\\s+TABLE\\s+(?!IF\\s)"
                            "|(?:ADD\\s+)?CONSTRAINT\\s+"
                            "|INDEX\\s+[A-Za-z_][A-Za-z0-9_]*\\s+ON\\s+)"
                            "([A-Za-z_][A-Za-z0-9_]*)"),
                        QRegularExpression::CaseInsensitiveOption);

                    // IN keyword of CREATE INDEX: the ON above must not
                    // catch "ON CONFLICT" upsert statements, hence INDEX
                    // is part of the pattern.

                    QRegularExpressionMatchIterator mit = re.globalMatch(text);

                    while (mit.hasNext())
                    {
                        const QString ident = mit.next().captured(1).toUpper();

                        if (reserved.contains(ident))
                        {
                            problems << ident;
                        }
                    }
                }
            }
            else if (reader.isEndElement())
            {
                if (reader.name() == QLatin1String("database"))
                {
                    inPsql = false;
                }
            }
        }

        QVERIFY2(!reader.hasError(),
                 qPrintable(QLatin1String("XML parse error: ") + reader.errorString()));

        QSet<QString> unique(problems.cbegin(), problems.cend());

        QVERIFY2(unique.isEmpty(),
                 qPrintable(QLatin1String("PostgreSQL reserved words used as bare identifiers in the QPSQL schema: ")
                            + QStringList(unique.values()).join(QLatin1String(", "))));
    }
};

QTEST_GUILESS_MAIN(DbSqlMysqlismTest)

#include "dbsqlmysqlism_utest.moc"
