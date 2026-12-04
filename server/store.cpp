#include "store.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMetaType>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
bool runQuery(QSqlQuery &query, const QString &sql, const QVariantList &values = {})
{
    if (values.isEmpty() && query.exec(sql))
        return true;

    if (!values.isEmpty() && query.prepare(sql)) {
        for (const QVariant &value : values)
            query.addBindValue(value);
        if (query.exec())
            return true;
    }

    qWarning().noquote() << "SQL 操作失败：" << query.lastError().text();
    return false;
}

QByteArray encodeFeature(const FaceVector &feature)
{
    QJsonArray values;
    for (double value : feature)
        values.append(value);
    return QJsonDocument(values).toJson(QJsonDocument::Compact);
}

QJsonObject toRecord(const Person &person, bool granted, double score, const QString &timestamp,
                     const QString &workstation)
{
    return {
        {"employeeNo", person.employeeNo},
        {"name", person.name},
        {"department", person.department},
        {"workstation", workstation},
        {"granted", granted},
        {"score", score},
        {"timestamp", timestamp}
    };
}
}

bool decodeFeature(const QJsonValue &value, FaceVector &feature)
{
    const QJsonArray values = value.toArray();
    if (values.size() != static_cast<qsizetype>(feature.size()))
        return false;

    double norm = 0.0;
    for (qsizetype i = 0; i < values.size(); ++i) {
        if (!values[i].isDouble())
            return false;
        const double number = values[i].toDouble();
        if (!std::isfinite(number))
            return false;
        feature[static_cast<std::size_t>(i)] = number;
        norm = std::hypot(norm, number);
    }

    if (!std::isfinite(norm) || norm < 1e-12)
        return false;

    for (double &number : feature)
        number /= norm;
    return true;
}

bool Store::open(const DatabaseConfig &config)
{
    mysql_ = config.mysql;
    const QString driver = mysql_ ? "QMYSQL" : "QSQLITE";
    if (!QSqlDatabase::isDriverAvailable(driver)) {
        qCritical().noquote() << "缺少 Qt SQL 驱动：" << driver
                              << "。可用驱动：" << QSqlDatabase::drivers().join(", ");
        return false;
    }

    db_ = QSqlDatabase::addDatabase(driver, "line_access");
    if (mysql_) {
        db_.setHostName(config.host);
        db_.setPort(config.port);
        db_.setDatabaseName(config.database);
        db_.setUserName(config.user);
        db_.setPassword(config.password);
    } else {
        if (config.path != ":memory:" && !QDir().mkpath(QFileInfo(config.path).absolutePath())) {
            qCritical().noquote() << "无法创建 SQLite 数据目录：" << config.path;
            return false;
        }
        db_.setDatabaseName(config.path);
        db_.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
    }

    if (!db_.open()) {
        qCritical().noquote() << "无法连接数据库：" << db_.lastError().text();
        return false;
    }

    if (!mysql_) {
        QSqlQuery query(db_);
        if (!runQuery(query, "PRAGMA foreign_keys = ON"))
            return false;
    }
    return initializeSchema() && loadEnrollments();
}

bool Store::initializeSchema()
{
    const QString keyType = mysql_
        ? "VARCHAR(64) CHARACTER SET utf8mb4 COLLATE utf8mb4_bin"
        : "TEXT";
    const QString tableOptions = mysql_ ? " ENGINE=InnoDB DEFAULT CHARSET=utf8mb4" : "";
    const QString recordId = mysql_ ? "BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY"
                                    : "INTEGER PRIMARY KEY AUTOINCREMENT";
    const QString recordIndex = mysql_ ? ", INDEX idx_access_employee_id (employee_no, id)" : "";

    QSqlQuery query(db_);
    const QString peopleSql = QString(
        "CREATE TABLE IF NOT EXISTS people ("
        "employee_no %1 NOT NULL PRIMARY KEY, "
        "name VARCHAR(80) NOT NULL, department VARCHAR(80) NOT NULL, "
        "workstation VARCHAR(64) NOT NULL)%2"
    ).arg(keyType, tableOptions);
    const QString featuresSql = QString(
        "CREATE TABLE IF NOT EXISTS face_features ("
        "employee_no %1 NOT NULL PRIMARY KEY, feature BLOB NOT NULL, "
        "FOREIGN KEY (employee_no) REFERENCES people (employee_no) ON DELETE CASCADE)%2"
    ).arg(keyType, tableOptions);
    const QString recordsSql = QString(
        "CREATE TABLE IF NOT EXISTS access_records ("
        "id %1, employee_no %2 NULL, person_name VARCHAR(80) NOT NULL, "
        "department VARCHAR(80) NOT NULL, workstation VARCHAR(64) NOT NULL, granted INTEGER NOT NULL, "
        "score DOUBLE NOT NULL, occurred_at VARCHAR(24) NOT NULL, "
        "FOREIGN KEY (employee_no) REFERENCES people (employee_no) ON DELETE SET NULL%3)%4"
    ).arg(recordId, keyType, recordIndex, tableOptions);

    if (!runQuery(query, peopleSql) || !runQuery(query, featuresSql)
        || !runQuery(query, recordsSql))
        return false;

    return mysql_ || runQuery(query,
        "CREATE INDEX IF NOT EXISTS idx_access_employee_id ON access_records (employee_no, id)");
}

bool Store::loadEnrollments()
{
    QSqlQuery query(db_);
    if (!runQuery(query,
        "SELECT people.employee_no, people.name, people.department, people.workstation, face_features.feature "
        "FROM people JOIN face_features ON face_features.employee_no = people.employee_no"))
        return false;

    while (query.next()) {
        Person person = {query.value(0).toString(), query.value(1).toString(),
                         query.value(2).toString(), query.value(3).toString()};
        const QJsonDocument stored = QJsonDocument::fromJson(query.value(4).toByteArray());
        FaceVector feature;
        if (!stored.isArray() || !decodeFeature(stored.array(), feature)) {
            qCritical().noquote() << "数据库包含无效的人脸特征，工号：" << person.employeeNo;
            return false;
        }
        enrollments_.insert(person.employeeNo, {person, feature});
    }
    return true;
}

bool Store::enroll(const Person &person, const FaceVector &feature)
{
    if (!db_.transaction()) {
        qWarning().noquote() << "无法启动录入事务：" << db_.lastError().text();
        return false;
    }

    const QString peopleSql = mysql_
        ? "INSERT INTO people (employee_no, name, department, workstation) VALUES (?, ?, ?, ?) "
          "ON DUPLICATE KEY UPDATE name = ?, department = ?, workstation = ?"
        : "INSERT INTO people (employee_no, name, department, workstation) VALUES (?, ?, ?, ?) "
          "ON CONFLICT (employee_no) DO UPDATE SET name = excluded.name, "
          "department = excluded.department, workstation = excluded.workstation";
    const QString featuresSql = mysql_
        ? "INSERT INTO face_features (employee_no, feature) VALUES (?, ?) "
          "ON DUPLICATE KEY UPDATE feature = ?"
        : "INSERT INTO face_features (employee_no, feature) VALUES (?, ?) "
          "ON CONFLICT (employee_no) DO UPDATE SET feature = excluded.feature";

    const QByteArray encoded = encodeFeature(feature);
    QVariantList personValues = {person.employeeNo, person.name, person.department, person.workstation};
    QVariantList featureValues = {person.employeeNo, encoded};
    if (mysql_) {
        personValues << person.name << person.department << person.workstation;
        featureValues << encoded;
    }

    QSqlQuery query(db_);
    if (!runQuery(query, peopleSql, personValues) || !runQuery(query, featuresSql, featureValues)) {
        db_.rollback();
        return false;
    }
    if (!db_.commit()) {
        qWarning().noquote() << "无法提交录入事务：" << db_.lastError().text();
        db_.rollback();
        return false;
    }

    enrollments_.insert(person.employeeNo, {person, feature});
    return true;
}

bool Store::verify(const FaceVector &feature, double threshold, const QString &workstation,
                   QJsonObject &record)
{
    const Enrollment *best = nullptr;
    double bestScore = -1.0;
    for (auto it = enrollments_.cbegin(); it != enrollments_.cend(); ++it) {
        const Enrollment &enrollment = it.value();
        const double score = std::clamp(
            std::inner_product(feature.cbegin(), feature.cend(), enrollment.feature.cbegin(), 0.0),
            -1.0, 1.0);
        if (!best || score > bestScore) {
            best = &enrollment;
            bestScore = score;
        }
    }

    const bool matched = best && bestScore >= threshold;
    const Person person = matched ? best->person : Person{};
    const bool granted = matched && (workstation.isEmpty() || workstation == person.workstation);
    const QString timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const double score = best ? bestScore : 0.0;
    QSqlQuery query(db_);
    const QVariant employeeNo = matched ? QVariant(person.employeeNo)
                                        : QVariant(QMetaType::fromType<QString>());
    const bool stored = runQuery(query,
        "INSERT INTO access_records "
        "(employee_no, person_name, department, workstation, granted, score, occurred_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?)",
        {
            employeeNo, matched ? person.name : QStringLiteral(""),
            matched ? person.department : QStringLiteral(""), workstation, granted ? 1 : 0,
            score, timestamp
        });

    if (stored)
        record = toRecord(person, granted, score, timestamp, workstation);
    return stored;
}

bool Store::history(const QString &employeeNo, int limit, QJsonArray &rows)
{
    QString sql = "SELECT employee_no, person_name, department, granted, score, occurred_at, workstation "
                  "FROM access_records ";
    QVariantList values;
    if (!employeeNo.isEmpty()) {
        sql += "WHERE employee_no = ? ";
        values.append(employeeNo);
    }
    sql += "ORDER BY id DESC LIMIT ?";
    values.append(limit);

    QSqlQuery query(db_);
    if (!runQuery(query, sql, values))
        return false;

    while (query.next()) {
        const Person person = {query.value(0).toString(), query.value(1).toString(),
                               query.value(2).toString(), {}};
        rows.append(toRecord(person, query.value(3).toInt() != 0, query.value(4).toDouble(),
                             query.value(5).toString(), query.value(6).toString()));
    }
    return true;
}
