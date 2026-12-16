#pragma once

#include "database.h"

#include <QStringList>
#include <functional>

struct Script
{
    QByteArray phase;
    QByteArray source;
};

struct Migration
{
    int sequence;
    QString version;
    QString name;
    QList<Script> scripts;
    QByteArray checksum;
};

QByteArray baselineSql();
QString versionAt(const QList<Migration> &migrations, int sequence);
int releaseTarget(const QList<Migration> &migrations, const QString &release);
QList<Migration> loadMigrations(const QString &path);
void migrate(const Database &db, const QList<Migration> &migrations, int target,
             const std::function<void(const Migration &)> &onApplied,
             const std::function<void(const QString &)> &onDetected);
