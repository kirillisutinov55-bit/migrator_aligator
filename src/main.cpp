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
    parser.addPositionalArgument(QStringLiteral("database"), QStringLiteral("Existing database file."));
    parser.addPositionalArgument(QStringLiteral("migrations"), QStringLiteral("Migration directory."));
    parser.process(application);

    try {
        const auto arguments = parser.positionalArguments();
        if (arguments.size() != 2)
            fail(QStringLiteral("Expected DATABASE and MIGRATIONS. Use --help for usage."));
        if (!QFileInfo(arguments[0]).isFile())
            fail(QStringLiteral("Expected an existing database file."));

        const auto migrations = loadMigrations(arguments[1]);
        const int target = parser.isSet(targetOption) ? releaseTarget(migrations, parser.value(targetOption))
                                                      : int(migrations.size()) + 1;
        const Database db(QFileInfo(arguments[0]).absoluteFilePath());
        QTextStream output(stdout);
        migrate(db, migrations, target, [&output](const Migration &migration) {
            output << "Applied v" << migration.version << " (" << migration.name << ')' << Qt::endl;
        }, [&output](const QString &version) {
            output << "Detected database version v" << version << " from its schema." << Qt::endl;
        });
        output << "Database at v" << versionAt(migrations, target) << '.' << Qt::endl;
        return 0;
    } catch (const std::exception &error) {
        QTextStream(stderr) << error.what() << Qt::endl;
        return 1;
    }
}
