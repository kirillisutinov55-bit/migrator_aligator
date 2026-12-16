#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <sqlite3.h>
#include <memory>

using Row = QList<QByteArray>;
using Rows = QList<Row>;

[[noreturn]] void fail(const QString &message);
QByteArray readFile(const QString &path);
void writeFile(const QString &path, const QByteArray &content);

class Database
{
public:
    explicit Database(const QString &path, int flags = SQLITE_OPEN_READWRITE);

    sqlite3 *handle() const { return connection.get(); }
    void execute(const QByteArray &sql) const;
    Rows query(const QByteArray &sql, const Row &parameters = {}) const;
    void runScript(const QByteArray &sql, bool ddl) const;
    void backupTo(const Database &target) const;

private:
    std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)> connection{nullptr, sqlite3_close_v2};
};
