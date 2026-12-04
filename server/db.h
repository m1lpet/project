#pragma once
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <sqlite3.h>

using Row = std::map<std::string, std::string>;

class Database {
public:
    explicit Database(const std::string& path);
    ~Database();

    void init();  // схема + демо-данные

    void exec(const std::string& sql);
    void exec(const std::string& sql, const std::vector<std::string>& args);

    std::vector<Row> query(const std::string& sql);
    std::vector<Row> query(const std::string& sql, const std::vector<std::string>& args);

    long long last_id();

private:
    sqlite3* db_ = nullptr;
    std::mutex mu_;
};