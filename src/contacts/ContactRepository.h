#pragma once
#include "database/DatabaseManager.h"

namespace lablink {
struct Contact {
    QString number, name, group;
    bool favorite = false;
};

class ContactRepository {
public:
    QList<Contact> load(const AccountKey& key, QString& error);
    bool setFavorite(const QString& number, bool enabled, QString& error);
private:
    AccountKey account;
};
}
