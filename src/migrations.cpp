#include "migrations.h"


#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QScopeGuard>

#include <algorithm>

QByteArray baselineSql()
{
    return readFile(QStringLiteral(":/baseline.sql"));
}

namespace {
Rows schema(const Database &db)
{
    auto rows = db.query(R"SQL(
        SELECT type, name, tbl_name, sql FROM sqlite_schema
        WHERE sql IS NOT NULL AND name NOT GLOB 'sqlite_*' AND name NOT IN ('_migration_history', '_migration_last_run')
        ORDER BY type, name
    )SQL");
    static const QRegularExpression trailing(QStringLiteral("[ \\t]+$"),
                                              QRegularExpression::MultilineOption);
    for (auto &row : rows) {
        auto definition = QString::fromUtf8(row[3]);
        definition.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).remove(trailing);
        row[3] = definition.toUtf8();
    }
    return rows;
}

void recordMigration(const Database &db, const Migration &migration)
{
    db.query("INSERT INTO _migration_history(sequence, version, migration, checksum) VALUES (?, ?, ?, ?)",
             {QByteArray::number(migration.sequence), migration.version.toUtf8(),
              migration.name.toUtf8(), migration.checksum});
}

int recoverHistory(const Database &db, const QList<Migration> &migrations)
{
    const auto actual = schema(db);
    Database reference(QStringLiteral(":memory:"), SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
    reference.execute(baselineSql());

    QList<int> matches;
    if (actual == schema(reference))
        matches.append(1);
    for (const auto &migration : migrations) {
        for (const auto &script : migration.scripts) {
            if (script.phase == "ddl")
                reference.runScript(script.source, true);
        }
        if (actual == schema(reference))
            matches.append(migration.sequence);
    }

    if (matches.isEmpty())
        fail(QStringLiteral("Cannot restore migration history: no known version matches the database schema."));
    if (matches.size() != 1) {
        QStringList versions;
        for (const int sequence : matches)
            versions.append(versionAt(migrations, sequence));
        fail(QStringLiteral("Cannot restore migration history: the schema matches multiple versions (%1).")
                 .arg(versions.join(QStringLiteral(", "))));
    }

    db.execute(R"SQL(
        CREATE TABLE _migration_history (
          sequence INTEGER PRIMARY KEY,
          version TEXT UNIQUE NOT NULL,
          migration TEXT NOT NULL,
          checksum TEXT,
          applied_at TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))
        );
        INSERT INTO _migration_history(sequence, version, migration) VALUES (1, '1', 'v1_baseline');
    )SQL");
    for (int i = 0; i < matches.first() - 1; ++i)
        recordMigration(db, migrations.at(i));
    return matches.first();
}
QByteArray checksum(const QList<Script> &scripts)
{
    QJsonArray serialized;
    for (const auto &script : scripts) {
        serialized.append(QJsonObject{
            {QStringLiteral("phase"), QString::fromLatin1(script.phase)},
            {QStringLiteral("source"), QString::fromUtf8(script.source)},
        });
    }
    return QCryptographicHash::hash(QJsonDocument(serialized).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha256).toHex();
}

}

static int migrationNumber(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("^v([1-9][0-9]{0,8})_[a-z][a-z0-9_]*$"));
    const auto match = pattern.match(name);
    if (!match.hasMatch())
        fail(QStringLiteral("Invalid migration folder name: %1. Use vNUMBER_description.").arg(name));
    return match.captured(1).toInt();
}
QString versionAt(const QList<Migration> &migrations, int sequence)
{
    return sequence == 1 ? QStringLiteral("1") : migrations.at(sequence - 2).version;
}

int releaseTarget(const QList<Migration> &migrations, const QString &release)
{
    if (release == QStringLiteral("1"))
        return 1;
    for (const auto &migration : migrations) {
        if (migration.version == release)
            return migration.sequence;
    }
    fail(QStringLiteral("Unknown target version v%1. Latest available: v%2.")
         .arg(release, versionAt(migrations, int(migrations.size()) + 1)));
}

QList<Migration> loadMigrations(const QString &path)
{
    QDir directory(path);
    if (!directory.exists())
        fail(QStringLiteral("Migration directory does not exist: %1").arg(path));
    const auto entries = directory.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System
                                                 | QDir::NoDotAndDotDot, QDir::Name);
    QList<std::pair<int, QFileInfo>> ordered;
    for (const auto &entry : entries) {
        if (!entry.isDir() || entry.isSymLink())
            fail(QStringLiteral("Expected a migration directory: %1").arg(entry.fileName()));
        ordered.append({migrationNumber(entry.fileName()), entry});
    }
    std::ranges::sort(ordered, {}, &std::pair<int, QFileInfo>::first);
    int previous = 1;
    QList<Migration> result;
    for (const auto &[release, entry] : ordered) {
        const auto name = entry.fileName();
        if (release != previous + 1) {
            fail(QStringLiteral("Duplicate or out-of-sequence migration v%1 after v%2: %3.")
                 .arg(QString::number(release), QString::number(previous), name));
        }
        const auto files = QDir(entry.filePath()).entryInfoList(QDir::AllEntries | QDir::Hidden
            | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
        if (files.isEmpty())
            fail(QStringLiteral("%1: expected ddl.sql and/or dml.sql.").arg(name));
        QList<Script> scripts;
        for (const auto &file : files) {
            static const QRegularExpression scriptName(
                QStringLiteral(R"(^(ddl|dml)(?:_[0-9]{2}_[a-z][a-z0-9_]*)?\.sql$)"));
            const auto match = scriptName.match(file.fileName());
            if (!file.isFile() || file.isSymLink() || !match.hasMatch())
                fail(QStringLiteral("%1: invalid SQL file %2.").arg(name, file.fileName()));
            const auto phase = match.captured(1).toLatin1();
            auto source = readFile(file.filePath());
            if (!QByteArrayView(source).isValidUtf8() || source.contains('\0'))
                fail(QStringLiteral("Invalid UTF-8 SQL: %1").arg(file.filePath()));
            scripts.append({phase, std::move(source)});
        }
        result.append({release, QString::number(release), name, scripts, checksum(scripts)});
        previous = release;
    }
    return result;
}

static int currentSequence(const Database &db, const QList<Migration> &migrations)
{
    if (db.query("SELECT name FROM pragma_table_info('_migration_history') WHERE name = 'sequence'").isEmpty())
        fail(QStringLiteral("Unsupported migration history format. Use a fresh copy of the input database."));
    const auto history = db.query("SELECT sequence, version, migration, checksum "
                                  "FROM _migration_history ORDER BY sequence");
    if (history.isEmpty() || history.first() != Row{"1", "1", "v1_baseline", QByteArray{}})
        fail(QStringLiteral("Invalid baseline history."));
    for (qsizetype i = 1; i < history.size(); ++i) {
        const auto &row = history[i];
        if (i > migrations.size())
            fail(QStringLiteral("Published migration missing: v%1.").arg(QString::fromUtf8(row[1])));
        const auto &migration = migrations[i - 1];
        if (row[0] != QByteArray::number(migration.sequence) || row[1] != migration.version.toUtf8()
            || row[2] != migration.name.toUtf8() || row[3] != migration.checksum)
            fail(QStringLiteral("Published migration changed or missing: %1.").arg(QString::fromUtf8(row[2])));
    }

    return int(history.size());
}

void migrate(const Database &db, const QList<Migration> &migrations, int target,
             const std::function<void(const Migration &)> &onApplied,
             const std::function<void(const QString &)> &onDetected)
{
    if (target < 1 || target > migrations.size() + 1)
        fail(QStringLiteral("Invalid migration target."));
    if (sqlite3_db_config(db.handle(), SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr) != SQLITE_OK)
        fail(QStringLiteral("Cannot enable SQLite defensive mode."));
    db.execute("PRAGMA foreign_keys = ON;");

    bool started = false;
    QByteArray runId;
    for (;;) {
        db.execute("BEGIN IMMEDIATE");
        const auto rollback = qScopeGuard([&db] {
            if (!sqlite3_get_autocommit(db.handle()))
                sqlite3_exec(db.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
        });
        const bool historyMissing = db.query(
            "SELECT 1 FROM sqlite_schema WHERE type = 'table' AND name = '_migration_history'").isEmpty();
        const int current = historyMissing ? recoverHistory(db, migrations) : currentSequence(db, migrations);
        if (target < current)
            fail(QStringLiteral("Cannot migrate backwards from v%1 to v%2.")
                 .arg(versionAt(migrations, current), versionAt(migrations, target)));
        if (!started) {
            db.execute("CREATE TABLE IF NOT EXISTS _migration_last_run ("
                       "id INTEGER PRIMARY KEY CHECK(id = 1), token TEXT NOT NULL, "
                       "start_version INTEGER NOT NULL, end_version INTEGER NOT NULL)");
            runId = db.query("SELECT hex(randomblob(16))").first().first();
            db.query("INSERT OR REPLACE INTO _migration_last_run VALUES (1, ?, ?, ?)",
                     {runId, QByteArray::number(current), QByteArray::number(current)});
            db.execute("COMMIT");
            started = true;
            if (historyMissing)
                onDetected(versionAt(migrations, current));
            if (target == current)
                return;
            continue;
        }
        if (target == current) {
            db.execute("COMMIT");
            return;
        }

        const auto &migration = migrations.at(current - 1);
        try {
            for (const auto &script : migration.scripts)
                db.runScript(script.source, script.phase == "ddl");
            recordMigration(db, migration);
            db.query("UPDATE _migration_last_run SET end_version = ? WHERE token = ?",
                     {QByteArray::number(migration.sequence), runId});
            db.execute("COMMIT");
        } catch (const std::exception &error) {
            fail(QStringLiteral("Migration v%1 (%2) failed: %3. Database remains at v%4.")
                     .arg(migration.version, migration.name, QString::fromUtf8(error.what()),
                          versionAt(migrations, current)));
        }
        onApplied(migration);
    }
}
