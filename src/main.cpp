#include "migrations.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QTextStream>

#ifdef MIGRATOR_SELF_TEST
int runMigratorTests(int argc, char *argv[]);
#endif

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("sqlite-migrator"));
#ifdef MIGRATOR_SELF_TEST
    if (argc > 1 && QByteArrayView(argv[1]) == "--self-test") {
        argv[1] = argv[0];
        return runMigratorTests(argc - 1, argv + 1);
    }
#endif

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Apply versioned SQLite migrations."));
    parser.addHelpOption();
    const QCommandLineOption targetOption(QStringLiteral("to"), QStringLiteral("Apply up to this version."),
                                          QStringLiteral("version"));
    parser.addOption(targetOption);
    const QCommandLineOption versionOption(QStringLiteral("current"), QStringLiteral("Show the recorded database version."));
    const QCommandLineOption historyOption(QStringLiteral("history"), QStringLiteral("Show migrations applied during the last run for this database."));
    parser.addOptions({versionOption, historyOption});
    parser.addPositionalArgument(QStringLiteral("database"), QStringLiteral("Existing database file."));
    parser.addPositionalArgument(QStringLiteral("migrations"), QStringLiteral("Migration directory for updates."), QStringLiteral("[migrations]"));
    parser.process(application);

    try {
        const auto arguments = parser.positionalArguments();
        const bool current = parser.isSet(versionOption);
        const bool history = parser.isSet(historyOption);
        if ((current && history) || ((current || history) && parser.isSet(targetOption)))
            fail(QStringLiteral("Choose one of --current, --history or --to."));
        if (arguments.size() != (current || history ? 1 : 2))
            fail(QStringLiteral("Expected DATABASE and, when migrating, MIGRATIONS. Use --help for usage."));
        if (!QFileInfo(arguments[0]).isFile())
            fail(QStringLiteral("Expected an existing database file."));

        const auto path = QFileInfo(arguments[0]).absoluteFilePath();
        QTextStream output(stdout);
        if (current || history) {
            const Database db(path, SQLITE_OPEN_READONLY);
            if (db.query("SELECT 1 FROM sqlite_schema WHERE type = 'table' AND name = '_migration_history'").isEmpty())
                fail(QStringLiteral("No recorded version: _migration_history is missing."));
            if (current) {
                const auto rows = db.query("SELECT version FROM _migration_history ORDER BY sequence DESC LIMIT 1");
                if (rows.isEmpty())
                    fail(QStringLiteral("No recorded version: _migration_history is empty."));
                output << "Database at v" << QString::fromUtf8(rows.first().first()) << '.' << Qt::endl;
            } else if (!db.query("SELECT 1 FROM sqlite_schema WHERE type = 'table' AND name = '_migration_last_run'").isEmpty()) {
                for (const auto &row : db.query(
                         "SELECT version, migration FROM _migration_history, _migration_last_run "
                         "WHERE sequence > start_version AND sequence <= end_version ORDER BY sequence"))
                    output << 'v' << QString::fromUtf8(row[0]) << "  " << QString::fromUtf8(row[1]) << Qt::endl;
            }
            return 0;
        }

        const auto migrations = loadMigrations(arguments[1]);
        const int target = parser.isSet(targetOption) ? releaseTarget(migrations, parser.value(targetOption))
                                                      : int(migrations.size()) + 1;
        const Database db(path);
        migrate(db, migrations, target, [&output](const Migration &migration) {
            output << "Applied v" << migration.version << " (" << migration.name << ')' << Qt::endl;
        }, [&output](const QString &version) {
            output << "Detected database version v" << version << " from its schema." << Qt::endl;
            output << "Restored _migration_history through v" << version << '.' << Qt::endl;
        });
        output << "Database at v" << versionAt(migrations, target) << '.' << Qt::endl;
        return 0;
    } catch (const std::exception &error) {
        QTextStream(stderr) << error.what() << Qt::endl;
        return 1;
    }
}
