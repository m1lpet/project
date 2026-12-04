#pragma once
#include <string>
#include <map>
#include <optional>
#include "db.h"

struct User {
    int id = 0;
    std::string role;
};

struct Message {
    std::string cmd;
    std::map<std::string, std::string> p;
    static Message parse(const std::string& raw);
    std::string serialize() const;
};

class Logic {
public:
    explicit Logic(Database& db) : db_(db) {}
    std::string handle(const Message& m, std::optional<User>& user);
private:
    Database& db_;
};