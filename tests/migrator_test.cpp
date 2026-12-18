
#include "migrations.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const auto root = QString::fromUtf8(MIGRATOR_SOURCE_DIR);

struct Fixture
{
    QTemporaryDir temp;
    const QString dbPath = temp.filePath(QStringLiteral("test.db"));
    const QString migrations = temp.filePath(QStringLiteral("migrations"));

    Fixture()
    {
        if (!temp.isValid() || !QDir().mkpath(migrations))
            fail(QStringLiteral("Cannot create test fixture."));
        for (const auto &entry : QDir(root + QStringLiteral("/migrations")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const auto target = QDir(migrations).filePath(entry.fileName());
            if (!QDir().mkpath(target))
                fail(QStringLiteral("Cannot copy migration directory."));
            for (const auto &file : QDir(entry.filePath()).entryInfoList(QDir::Files)) {
                if (!QFile::copy(file.filePath(), QDir(target).filePath(file.fileName())))
                    fail(QStringLiteral("Cannot copy migration."));
            }
        }
        Database db(dbPath, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
        const auto original = qEnvironmentVariable("MIGRATOR_TEST_DB");
        if (original.isEmpty()) {
            db.execute(baselineSql());
        } else {
            const Database source(original, SQLITE_OPEN_READONLY);
            source.backupTo(db);
        }
    }

    struct Result { int code; QByteArray out; QByteArray error; };

    Result run(const QStringList &options = {}) const
    {
        QProcess process;
        process.setWorkingDirectory(temp.path());
        QStringList arguments{dbPath};
        if (!options.contains(QStringLiteral("--current")) && !options.contains(QStringLiteral("--history")))
            arguments.append(migrations);
        process.start(QCoreApplication::applicationFilePath(), arguments + options);
        if (!process.waitForStarted() || !process.waitForFinished(30000))
            fail(process.errorString());
        return {process.exitCode(), process.readAllStandardOutput(), process.readAllStandardError()};
    }
};

QStringList toVersion(const QString &release)
{
    return {QStringLiteral("--to"),
            release};
}

}

class MigratorTest : public QObject
{
    Q_OBJECT

private slots:
    void upgradeAndRepeat()
    {
        Fixture test;
        const Database db(test.dbPath);
        const auto migrations = loadMigrations(test.migrations);
        const int latest = int(migrations.size()) + 1;
        const auto latestVersion = versionAt(migrations, latest);
        const auto count = db.query("SELECT count(*) FROM materials");
        const auto initial = test.run(toVersion(QStringLiteral("9")));
        QVERIFY2(initial.code == 0, initial.error.constData());
        QCOMPARE(initial.out.count("Applied "), 8);
        QCOMPARE(db.query("SELECT count(*) FROM materials"), count);
        const auto next = test.run();
        QVERIFY2(next.code == 0, next.error.constData());
        const auto repeat = test.run(toVersion(latestVersion));
        QVERIFY2(repeat.code == 0, repeat.error.constData());
        QCOMPARE(repeat.out.trimmed(), "Database at v" + latestVersion.toUtf8() + '.');
        QCOMPARE(db.query("PRAGMA integrity_check"), Rows{Row{"ok"}});
        QVERIFY(db.query("PRAGMA foreign_key_check").isEmpty());
        QCOMPARE(db.query("SELECT count(*) FROM _migration_history"),
                 Rows{Row{QByteArray::number(latest)}});
    }

    void rollbackPreservesCommittedVersions()
    {
        Fixture test;
        Fixture expected;
        QCOMPARE(test.run(toVersion(QStringLiteral("2"))).code, 0);
        QCOMPARE(expected.run(toVersion(QStringLiteral("3"))).code, 0);
        const auto directory = QDir(test.migrations).filePath(QStringLiteral("v4_review_columns"));
        writeFile(QDir(directory).filePath(QStringLiteral("dml.sql")),
                  "INSERT INTO catalog_labels VALUES ('rollback_probe_1', 'temporary');"
                  "INSERT INTO catalog_labels VALUES ('rollback_probe_2', 'temporary');"
                  "SELECT * FROM missing_table;");
        const auto result = test.run(toVersion(QStringLiteral("5")));
        QCOMPARE(result.code, 1);
        QVERIFY(result.out.contains("Applied v3 ("));
        QVERIFY(!result.out.contains("Applied v4"));
        QVERIFY(result.error.contains("Migration v4"));
        QVERIFY(result.error.contains("Database remains at v3."));
        QCOMPARE(test.run({QStringLiteral("--history")}).out.trimmed(), QByteArray("v3  v3_material_properties"));
        const Database db(test.dbPath);
        const Database reference(expected.dbPath);
        QCOMPARE(db.query("SELECT name, sql FROM sqlite_schema ORDER BY name"),
                 reference.query("SELECT name, sql FROM sqlite_schema ORDER BY name"));
        QCOMPARE(db.query("SELECT code, label FROM catalog_labels ORDER BY code"),
                 reference.query("SELECT code, label FROM catalog_labels ORDER BY code"));
        QCOMPARE(db.query("SELECT sequence, version, migration, checksum FROM _migration_history ORDER BY sequence"),
                 reference.query("SELECT sequence, version, migration, checksum FROM _migration_history ORDER BY sequence"));

        QVERIFY(QFile::remove(QDir(directory).filePath(QStringLiteral("dml.sql"))));
        const auto retry = test.run(toVersion(QStringLiteral("5")));
        QVERIFY2(retry.code == 0, retry.error.constData());
        QVERIFY(retry.out.contains("Applied v4"));
        QVERIFY(!retry.out.contains("Applied v3 ("));
    }

    void lastRunAndCurrentVersion()
    {
        Fixture test;
        const QStringList history{QStringLiteral("--history")};
        const QStringList current{QStringLiteral("--current")};
        QCOMPARE(test.run(current).code, 1);
        QCOMPARE(test.run(toVersion(QStringLiteral("7"))).code, 0);
        QCOMPARE(test.run(current).out.trimmed(), QByteArray("Database at v7."));
        QCOMPARE(test.run(toVersion(QStringLiteral("9"))).code, 0);
        QCOMPARE(test.run(current).out.trimmed(), QByteArray("Database at v9."));
        const auto result = test.run(history);
        QCOMPARE(result.code, 0);
        QCOMPARE(result.out.trimmed().replace("\r\n", "\n"),
                 QByteArray("v8  v8_solver_catalog\nv9  v9_review_notes"));
        QCOMPARE(test.run(toVersion(QStringLiteral("9"))).code, 0);
        QVERIFY(test.run(history).out.isEmpty());
        QCOMPARE(test.run({QStringLiteral("--history"), QStringLiteral("--current")}).code, 1);
    }

    void targetBoundaries()
    {
        Fixture test;
        QCOMPARE(test.run(toVersion(QStringLiteral("8"))).code, 0);
        const auto same = test.run(toVersion(QStringLiteral("8")));
        QCOMPARE(same.code, 0);
        QCOMPARE(same.out.trimmed(), QByteArray("Database at v8."));
        const auto lower = test.run(toVersion(QStringLiteral("7")));
        QCOMPARE(lower.code, 1);
        QVERIFY(lower.error.contains("Cannot migrate backwards from v8 to v7"));
        const auto unknown = test.run(toVersion(QStringLiteral("99")));
        QCOMPARE(unknown.code, 1);
        QVERIFY(unknown.error.contains("Unknown target version"));
        const Database db(test.dbPath);
        QCOMPARE(db.query("SELECT version FROM _migration_history ORDER BY sequence DESC LIMIT 1"), Rows{Row{"8"}});
    }

    void recoverMissingHistory()
    {
        Fixture unique;
        QCOMPARE(unique.run(toVersion(QStringLiteral("8"))).code, 0);
        const Database known(unique.dbPath);
        known.execute("DROP TABLE _migration_history");
        const auto recovered = unique.run(toVersion(QStringLiteral("10")));
        QVERIFY2(recovered.code == 0, recovered.error.constData());
        QVERIFY(recovered.out.startsWith("Detected database version v8 from its schema."));
        QCOMPARE(recovered.out.count("Applied "), 2);
        QCOMPARE(known.query("SELECT version FROM _migration_history ORDER BY sequence DESC LIMIT 1"), Rows{Row{"10"}});

        Fixture ambiguous;
        QCOMPARE(ambiguous.run(toVersion(QStringLiteral("4"))).code, 0);
        const Database ambiguousDb(ambiguous.dbPath);
        ambiguousDb.execute("DROP TABLE _migration_history");
        const auto multiple = ambiguous.run();
        QCOMPARE(multiple.code, 1);
        QVERIFY(multiple.error.contains("multiple versions (4, 5, 6)"));
        QVERIFY(ambiguousDb.query("SELECT name FROM sqlite_schema WHERE name = '_migration_history'").isEmpty());

        Fixture unknown;
        const Database unknownDb(unknown.dbPath);
        unknownDb.execute("CREATE TABLE unknown_schema(id INTEGER PRIMARY KEY)");
        const auto unmatched = unknown.run();
        QCOMPARE(unmatched.code, 1);
        QVERIFY(unmatched.error.contains("no known version matches"));
        QVERIFY(unknownDb.query("SELECT name FROM sqlite_schema WHERE name = '_migration_history'").isEmpty());
    }
    void immutableHistory()
    {
        Fixture test;
        const auto applied = test.run(toVersion(QStringLiteral("8")));
        QVERIFY2(applied.code == 0, applied.error.constData());
        const auto changed = QDir(test.migrations).filePath(QStringLiteral("v2_catalog_setup/dml.sql"));
        writeFile(changed, "SELECT 1;");
        QVERIFY(test.run(toVersion(QStringLiteral("8"))).error.contains("changed or missing: v2_catalog_setup"));
        QVERIFY(QDir(test.migrations).mkdir(QStringLiteral("v2_duplicate")));
        writeFile(QDir(test.migrations).filePath(QStringLiteral("v2_duplicate/dml.sql")), "SELECT 1;");
        QVERIFY(test.run(toVersion(QStringLiteral("8"))).error.contains("Duplicate or out-of-sequence"));
    }

    void alterTableAndApplyDml()
    {
        Fixture test;
        const auto release = QString::number(loadMigrations(test.migrations).size() + 2);
        const auto name = QStringLiteral("v%1_alter_table_test").arg(release);
        const auto directory = QDir(test.migrations).filePath(name);
        QVERIFY(QDir().mkdir(directory));
        writeFile(QDir(directory).filePath(QStringLiteral("ddl.sql")), R"SQL(
            CREATE TABLE qt_audit_original (id INTEGER, label TEXT, unused TEXT);
            ALTER TABLE qt_audit_original RENAME TO qt_audit_result;
            ALTER TABLE qt_audit_result RENAME COLUMN label TO caption;
            ALTER TABLE qt_audit_result DROP COLUMN unused;
            CREATE TABLE qt_audit_aux (id INTEGER);
            DROP TABLE qt_audit_aux;
        )SQL");
        writeFile(QDir(directory).filePath(QStringLiteral("dml.sql")), R"SQL(
            WITH input(id, caption) AS (VALUES (7, 'planned; text'))
            INSERT INTO qt_audit_result SELECT * FROM input;
            UPDATE qt_audit_result SET caption = 'confirmed';
        )SQL");
        const auto applied = test.run(toVersion(release));
        QVERIFY2(applied.code == 0, applied.error.constData());
        const Database db(test.dbPath);
        QCOMPARE(db.query("SELECT caption FROM qt_audit_result"), Rows{Row{"confirmed"}});
        QVERIFY(db.query("SELECT name FROM pragma_table_info('qt_audit_result') "
                         "WHERE name = 'unused'").isEmpty());
        QVERIFY(db.query("SELECT name FROM sqlite_schema WHERE name = 'qt_audit_aux'").isEmpty());
    }

    void nativeVersionHistory()
    {
        Fixture test;
        const auto stage = test.run(toVersion(QStringLiteral("7")));
        QVERIFY2(stage.code == 0, stage.error.constData());
        const Database db(test.dbPath);
        const auto history = db.query("SELECT version, migration, checksum, applied_at FROM _migration_history ORDER BY sequence");
        const auto result = test.run();
        QVERIFY2(result.code == 0, result.error.constData());
        QVERIFY(result.out.contains("Applied v8 ("));
        QVERIFY(result.out.contains("Applied v9 ("));
        QVERIFY(result.out.contains("Applied v10 ("));
        QVERIFY(!result.out.contains("Applied v7 ("));
        QCOMPARE(db.query("SELECT version, migration, checksum, applied_at FROM _migration_history "
                          "WHERE sequence <= 7 ORDER BY sequence"), history);
        const Rows expected{{"7", "text"}, {"8", "text"}, {"9", "text"}, {"10", "text"}};
        QCOMPARE(db.query("SELECT version, typeof(version) FROM _migration_history "
                          "WHERE sequence BETWEEN 7 AND 10 ORDER BY sequence"), expected);
    }

    void invalidScriptsDoNotAdvanceVersion()
    {
        Fixture test;
        const auto initial = test.run(toVersion(QStringLiteral("2")));
        QVERIFY2(initial.code == 0, initial.error.constData());
        const auto draft = QDir(test.migrations).filePath(QStringLiteral("v3_material_properties/dml.sql"));
        const Database db(test.dbPath);
        const auto description = db.query("SELECT id, description FROM materials ORDER BY id");
        writeFile(draft, "-- empty migration\n;\n");
        const auto blank = test.run(toVersion(QStringLiteral("3")));
        QCOMPARE(blank.code, 1);
        QVERIFY(blank.error.contains("contains no SQL statements"));
        writeFile(draft, "UPDATE materials SET description = 'temporary'; UPDATE materials SET description = ?;");
        const auto unbound = test.run(toVersion(QStringLiteral("3")));
        QCOMPARE(unbound.code, 1);
        QVERIFY(unbound.error.contains("unbound SQL parameters"));
        writeFile(draft, "SELECT 1; -- incomplete UTF-8: \xc3");
        const auto encoding = test.run(toVersion(QStringLiteral("3")));
        QCOMPARE(encoding.code, 1);
        QVERIFY(encoding.error.contains("Invalid UTF-8 SQL"));
        QCOMPARE(db.query("SELECT version FROM _migration_history ORDER BY sequence DESC LIMIT 1"), Rows{Row{"2"}});
        QCOMPARE(db.query("SELECT id, description FROM materials ORDER BY id"), description);
    }
};

int runMigratorTests(int argc, char *argv[])
{
    MigratorTest tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "migrator_test.moc"
