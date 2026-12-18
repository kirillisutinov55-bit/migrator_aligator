#include "database.h"

#include <QFile>
#include <QSaveFile>
#include <QScopeGuard>

#include <stdexcept>

namespace {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

void check(sqlite3 *db, int status)
{
    if (status != SQLITE_OK)
        fail(QString::fromUtf8(sqlite3_errmsg(db)));
}

bool isName(const char *value, const char *name)
{
    return value && sqlite3_stricmp(value, name) == 0;
}

struct ScriptAuthorization
{
    bool ddl;
    bool alterTable = false;
};

int authorize(void *context, int action, const char *first, const char *second,
              const char *database, const char *)
{
    const auto &script = *static_cast<ScriptAuthorization *>(context);
    const bool ddl = script.ddl;
    if (isName(first, "_migration_history") || isName(second, "_migration_history")
        || isName(first, "_migration_last_run") || isName(second, "_migration_last_run"))
        return SQLITE_DENY;
    // SQLite passes the schema as the first argument for ALTER TABLE.
    if (action == SQLITE_ALTER_TABLE)
        return script.alterTable && isName(first, "main") ? SQLITE_OK : SQLITE_DENY;
    if (database && !isName(database, "main")) {
        // ALTER TABLE reparses and updates definitions in SQLite's temporary schema.
        const bool schemaUpdate = action == SQLITE_UPDATE
                                  && (isName(second, "sql") || isName(second, "tbl_name"));
        return script.alterTable && isName(database, "temp") && isName(first, "sqlite_temp_master")
                       && (action == SQLITE_READ || schemaUpdate) ? SQLITE_OK : SQLITE_DENY;
    }

    switch (action) {
    case SQLITE_READ:
    case SQLITE_SELECT:
    case SQLITE_RECURSIVE:
        return SQLITE_OK;
    case SQLITE_INSERT:
    case SQLITE_UPDATE:
    case SQLITE_DELETE:
        return ddl || !first || sqlite3_strnicmp(first, "sqlite_", 7) != 0 ? SQLITE_OK : SQLITE_DENY;
    case SQLITE_FUNCTION:
        return isName(second, "load_extension") ? SQLITE_DENY : SQLITE_OK;
    case SQLITE_CREATE_TABLE:
    case SQLITE_DROP_TABLE:
    case SQLITE_CREATE_INDEX:
    case SQLITE_DROP_INDEX:
    case SQLITE_CREATE_VIEW:
    case SQLITE_DROP_VIEW:
    case SQLITE_CREATE_TRIGGER:
    case SQLITE_DROP_TRIGGER:
    case SQLITE_REINDEX:
        return ddl ? SQLITE_OK : SQLITE_DENY;
    case SQLITE_PRAGMA:
        return ddl && isName(first, "quick_check") ? SQLITE_OK : SQLITE_DENY;
    default:
        return SQLITE_DENY;
    }
}

QByteArray leadingKeyword(QByteArrayView sql)
{
    while (!sql.empty()) {
        const char ch = sql.front();
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == ';') {
            sql = sql.sliced(1);
        } else if (sql.startsWith("--")) {
            const auto end = sql.indexOf('\n');
            sql = end < 0 ? QByteArrayView{} : sql.sliced(end + 1);
        } else if (sql.startsWith("/*")) {
            const auto end = sql.indexOf("*/", 2);
            sql = end < 0 ? QByteArrayView{} : sql.sliced(end + 2);
        } else {
            break;
        }
    }
    qsizetype length = 0;
    while (length < sql.size()) {
        const auto c = sql[length];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')))
            break;
        ++length;
    }
    return sql.first(length).toByteArray().toUpper();
}
}

void fail(const QString &message)
{
    throw std::runtime_error(message.toUtf8().constData());
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        fail(QStringLiteral("Cannot read %1: %2").arg(path, file.errorString()));
    const auto content = file.readAll();
    if (file.error() != QFileDevice::NoError)
        fail(QStringLiteral("Cannot read %1: %2").arg(path, file.errorString()));
    return content;
}

void writeFile(const QString &path, const QByteArray &content)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size() || !file.commit())
        fail(QStringLiteral("Cannot write %1: %2").arg(path, file.errorString()));
}

Database::Database(const QString &path, int flags)
{
    sqlite3 *db = nullptr;
    const auto result = sqlite3_open_v2(path.toUtf8().constData(), &db, flags, nullptr);
    connection.reset(db);
    if (!db)
        fail(QString::fromUtf8(sqlite3_errstr(result)));
    check(db, result);
    check(db, sqlite3_busy_timeout(db, 10000));
}

void Database::execute(const QByteArray &sql) const
{
    check(handle(), sqlite3_exec(handle(), sql.constData(), nullptr, nullptr, nullptr));
}

Rows Database::query(const QByteArray &sql, const Row &parameters) const
{
    sqlite3_stmt *prepared = nullptr;
    const auto status = sqlite3_prepare_v2(handle(), sql.constData(), -1, &prepared, nullptr);
    Statement statement(prepared, sqlite3_finalize);
    check(handle(), status);
    for (int i = 0; i < parameters.size(); ++i) {
        const auto &value = parameters[i];
        check(handle(), sqlite3_bind_text64(prepared, i + 1, value.constData(),
                                            value.size(), SQLITE_TRANSIENT, SQLITE_UTF8));
    }

    Rows rows;
    int step;
    while ((step = sqlite3_step(prepared)) == SQLITE_ROW) {
        Row row;
        for (int column = 0; column < sqlite3_column_count(prepared); ++column) {
            const auto *text = reinterpret_cast<const char *>(sqlite3_column_text(prepared, column));
            row.append(QByteArray(text, sqlite3_column_bytes(prepared, column)));
        }
        rows.append(std::move(row));
    }
    if (step != SQLITE_DONE)
        check(handle(), step);
    return rows;
}

void Database::runScript(const QByteArray &sql, bool ddl) const
{
    ScriptAuthorization authorization{ddl};
    check(handle(), sqlite3_set_authorizer(handle(), authorize, &authorization));
    const auto restore = qScopeGuard([this] {
        sqlite3_set_authorizer(handle(), nullptr, nullptr);
    });
    const char *current = sql.constData();
    if (sql.startsWith("\xef\xbb\xbf"))
        current += 3;
    const char *end = sql.constData() + sql.size();
    bool executed = false;
    while (current < end) {
        const auto keyword = leadingKeyword(QByteArrayView(current, end - current));
        authorization.alterTable = ddl && keyword == "ALTER";
        const bool allowed = ddl ? keyword == "CREATE" || keyword == "ALTER" || keyword == "DROP"
                                 : keyword == "SELECT" || keyword == "INSERT" || keyword == "DELETE"
                                       || keyword == "UPDATE" || keyword == "WITH";
        sqlite3_stmt *prepared = nullptr;
        const char *tail = nullptr;
        const auto status = sqlite3_prepare_v2(handle(), current, -1, &prepared, &tail);
        Statement statement(prepared, sqlite3_finalize);
        check(handle(), status);
        if (!prepared)
            break;
        if (!allowed)
            fail(ddl ? QStringLiteral("Unexpected statement in ddl.sql.")
                     : QStringLiteral("Unexpected statement in dml.sql."));
        if (sqlite3_bind_parameter_count(prepared) != 0)
            fail(QStringLiteral("Migration contains unbound SQL parameters."));
        int step;
        do {
            step = sqlite3_step(prepared);
        } while (step == SQLITE_ROW);
        if (step != SQLITE_DONE)
            check(handle(), step);
        executed = true;
        current = tail;
    }
    if (!executed)
        fail(QStringLiteral("Migration file contains no SQL statements."));
}

void Database::backupTo(const Database &target) const
{
    auto *backup = sqlite3_backup_init(target.handle(), "main", handle(), "main");
    if (!backup)
        fail(QString::fromUtf8(sqlite3_errmsg(target.handle())));
    const int step = sqlite3_backup_step(backup, -1);
    const int finish = sqlite3_backup_finish(backup);
    if (step != SQLITE_DONE)
        check(target.handle(), step);
    check(target.handle(), finish);
}
