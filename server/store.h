#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSqlDatabase>
#include <QString>
#include <array>

using FaceVector = std::array<double, 128>;

struct Person {
    QString employeeNo;
    QString name;
    QString department;
    QString workstation;
};

struct DatabaseConfig {
    bool mysql = false;
    QString path;
    QString host;
    quint16 port = 3306;
    QString database;
    QString user;
    QString password;
};

bool decodeFeature(const QJsonValue &value, FaceVector &feature);

class Store {
public:
    bool open(const DatabaseConfig &config);
    bool enroll(const Person &person, const FaceVector &feature);
    bool verify(const FaceVector &feature, double threshold, const QString &workstation,
                QJsonObject &record);
    bool history(const QString &employeeNo, int limit, QJsonArray &rows);

private:
    struct Enrollment {
        Person person;
        FaceVector feature;
    };

    bool initializeSchema();
    bool loadEnrollments();

    QSqlDatabase db_;
    QMap<QString, Enrollment> enrollments_;
    bool mysql_ = false;
};
