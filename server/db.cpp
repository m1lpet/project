#include "db.h"
#include <stdexcept>
#include <string>

namespace {
    void bind_all(sqlite3_stmt* st, const std::vector<std::string>& args) {
        for (size_t i = 0; i < args.size(); ++i)
            sqlite3_bind_text(st, static_cast<int>(i + 1),
                              args[i].c_str(), -1, SQLITE_TRANSIENT);
    }
}

Database::Database(const std::string& path) {
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK)
        throw std::runtime_error("open db failed");
}
Database::~Database() { if (db_) sqlite3_close(db_); }

void Database::exec(const std::string& sql) {
    std::lock_guard<std::mutex> lk(mu_);
    char* err = nullptr;
    if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
        std::string m = err ? err : "sql error";
        sqlite3_free(err);
        throw std::runtime_error(m);
    }
}

void Database::exec(const std::string& sql, const std::vector<std::string>& args) {
    std::lock_guard<std::mutex> lk(mu_);
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(db_));
    bind_all(st, args);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE && rc != SQLITE_ROW)
        throw std::runtime_error("exec failed: " + std::string(sqlite3_errmsg(db_)));
}

std::vector<Row> Database::query(const std::string& sql) {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<Row> rows;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK)
        return rows;
    while (sqlite3_step(st) == SQLITE_ROW) {
        Row r;
        int n = sqlite3_column_count(st);
        for (int i = 0; i < n; ++i) {
            auto* t = reinterpret_cast<const char*>(sqlite3_column_text(st, i));
            r[sqlite3_column_name(st, i)] = t ? t : "";
        }
        rows.push_back(std::move(r));
    }
    sqlite3_finalize(st);
    return rows;
}

std::vector<Row> Database::query(const std::string& sql, const std::vector<std::string>& args) {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<Row> rows;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK)
        return rows;
    bind_all(st, args);
    while (sqlite3_step(st) == SQLITE_ROW) {
        Row r;
        int n = sqlite3_column_count(st);
        for (int i = 0; i < n; ++i) {
            auto* t = reinterpret_cast<const char*>(sqlite3_column_text(st, i));
            r[sqlite3_column_name(st, i)] = t ? t : "";
        }
        rows.push_back(std::move(r));
    }
    sqlite3_finalize(st);
    return rows;
}


long long Database::last_id() {
    std::lock_guard<std::mutex> lk(mu_);
    return sqlite3_last_insert_rowid(db_);
}

void Database::init() {
    // ---------- схема ----------
    exec(R"SQL(
    PRAGMA foreign_keys = ON;
    CREATE TABLE IF NOT EXISTS films(id INTEGER PRIMARY KEY AUTOINCREMENT,
        title TEXT NOT NULL, genre TEXT, duration_min INTEGER);
    CREATE TABLE IF NOT EXISTS halls(id INTEGER PRIMARY KEY AUTOINCREMENT,
        name TEXT NOT NULL, rows_count INTEGER, seats_per_row INTEGER);
    CREATE TABLE IF NOT EXISTS seats(id INTEGER PRIMARY KEY AUTOINCREMENT,
        hall_id INTEGER, row_no INTEGER, seat_no INTEGER,
        UNIQUE(hall_id,row_no,seat_no));
    CREATE TABLE IF NOT EXISTS sessions(id INTEGER PRIMARY KEY AUTOINCREMENT,
        film_id INTEGER, hall_id INTEGER, start_time TEXT, price REAL);
    CREATE TABLE IF NOT EXISTS users(id INTEGER PRIMARY KEY AUTOINCREMENT,
        login TEXT UNIQUE NOT NULL, password TEXT NOT NULL,
        role TEXT NOT NULL DEFAULT 'buyer');
    CREATE TABLE IF NOT EXISTS bookings(id INTEGER PRIMARY KEY AUTOINCREMENT,
        session_id INTEGER, seat_id INTEGER, user_id INTEGER,
        status TEXT NOT NULL DEFAULT 'active',
        created_at TEXT DEFAULT CURRENT_TIMESTAMP);
    CREATE UNIQUE INDEX IF NOT EXISTS ux_active_booking
        ON bookings(session_id,seat_id) WHERE status='active';
    )SQL");

    // ---------- демо-данные: только если пусто ----------
    auto c = query("SELECT COUNT(*) AS c FROM films");
    if (!c.empty() && c[0]["c"] == "0") {
        // фильм
        exec("INSERT INTO films(title,genre,duration_min) VALUES('Матрица','фантастика',136);");

        // три зала разной вместимости
        exec("INSERT INTO halls(name,rows_count,seats_per_row) VALUES('Зал 1',3,4);");  // 12 мест
        exec("INSERT INTO halls(name,rows_count,seats_per_row) VALUES('Зал 2',4,6);");  // 24 места
        exec("INSERT INTO halls(name,rows_count,seats_per_row) VALUES('Зал 3',5,8);");  // 40 мест

        // места для каждого зала
        struct Hall { int id, rows, seats; };
        Hall halls[] = { {1,3,4}, {2,4,6}, {3,5,8} };
        for (auto& h : halls)
            for (int r = 1; r <= h.rows; ++r)
                for (int s = 1; s <= h.seats; ++s)
                    exec("INSERT INTO seats(hall_id,row_no,seat_no) VALUES(?,?,?)",
                         { std::to_string(h.id), std::to_string(r), std::to_string(s) });

        // по одному сеансу в каждом зале
        exec("INSERT INTO sessions(film_id,hall_id,start_time,price) "
             "VALUES(1,1,'2025-01-10 18:00',350);");
        exec("INSERT INTO sessions(film_id,hall_id,start_time,price) "
             "VALUES(1,2,'2025-01-10 20:00',400);");
        exec("INSERT INTO sessions(film_id,hall_id,start_time,price) "
             "VALUES(1,3,'2025-01-10 22:00',450);");

        // пользователи
        exec("INSERT INTO users(login,password,role) VALUES('admin','admin','admin');");
        exec("INSERT INTO users(login,password,role) VALUES('user','user','buyer');");
    }
}