#include "logic.h"
#include <sstream>
#include <stdexcept>

Message Message::parse(const std::string& raw) {
    Message m;
    std::stringstream ss(raw);
    std::string tok;
    while (std::getline(ss, tok, ';')) {
        auto eq = tok.find('=');
        if (eq == std::string::npos) continue;
        std::string k = tok.substr(0, eq), v = tok.substr(eq + 1);
        if (k == "cmd") m.cmd = v;
        else m.p[k] = v;
    }
    return m;
}

std::string Message::serialize() const {
    std::string out = "cmd=" + cmd;
    for (auto& [k, v] : p) out += ";" + k + "=" + v;
    return out;
}

static std::string err(const std::string& code, const std::string& msg = "") {
    return "status=ERROR;code=" + code + ";message=" + msg;
}
static std::string ok(const std::string& extra = "") {
    return extra.empty() ? "status=OK" : "status=OK;" + extra;
}
static int to_int(const std::string& s, int def = -1) {
    try { return std::stoi(s); } catch (...) { return def; }
}

std::string Logic::handle(const Message& m, std::optional<User>& user) {
    // ---------- регистрация ----------
    if (m.cmd == "REGISTER") {
        std::string login = m.p.count("login")    ? m.p.at("login")    : "";
        std::string pass  = m.p.count("password") ? m.p.at("password") : "";
        if (login.empty() || pass.empty())
            return err("BAD_REQUEST", "Нужны login и password");
        if (login.size() < 3)
            return err("BAD_REQUEST", "Логин минимум 3 символа");
        auto exists = db_.query("SELECT id FROM users WHERE login=?", { login });
        if (!exists.empty())
            return err("LOGIN_TAKEN", "Логин уже занят");
        try {
            db_.exec("INSERT INTO users(login,password,role) VALUES(?,?,'buyer')",
                     { login, pass });
        } catch (const std::exception& e) {
            return err("SERVER_ERROR", e.what());
        }
        return ok("user_id=" + std::to_string(db_.last_id()));
    }

    // ---------- просмотр ----------
    if (m.cmd == "LIST_FILMS") {
        std::string body;
        for (auto& r : db_.query("SELECT id,title,genre,duration_min FROM films"))
            body += "film=" + r.at("id") + "~" + r.at("title") + "~" +
                    r.at("genre") + "~" + r.at("duration_min") + "|";
        return ok("payload=" + body);
    }
    if (m.cmd == "LIST_SESSIONS") {
        std::string body;
        for (auto& r : db_.query(
                "SELECT s.id, f.title, s.start_time, h.name AS hall, s.price "
                "FROM sessions s JOIN films f ON f.id=s.film_id "
                "JOIN halls h ON h.id=s.hall_id"))
            body += "sess=" + r.at("id") + "~" + r.at("title") + "~" +
                    r.at("start_time") + "~" + r.at("hall") + "~" +
                    r.at("price") + "|";
        return ok("payload=" + body);
    }
    if (m.cmd == "GET_SEATS") {
        int sid = to_int(m.p.count("session_id") ? m.p.at("session_id") : "");
        if (sid <= 0) return err("BAD_REQUEST");
        std::string body;
        for (auto& r : db_.query(
                "SELECT se.id, se.row_no, se.seat_no, "
                "CASE WHEN b.id IS NULL THEN 0 ELSE 1 END AS taken "
                "FROM sessions ss JOIN seats se ON se.hall_id = ss.hall_id "
                "LEFT JOIN bookings b ON b.session_id = ss.id "
                "                    AND b.seat_id = se.id AND b.status='active' "
                "WHERE ss.id = ?",
                { std::to_string(sid) }))
            body += "seat=" + r.at("id") + "~" + r.at("row_no") + "~" +
                    r.at("seat_no") + "~" + r.at("taken") + "|";
        return ok("payload=" + body);
    }

    // ---------- бронирование (row/seat) ----------
    if (m.cmd == "BOOK") {
        if (!user) return err("AUTH_REQUIRED");
        int sid  = to_int(m.p.count("session_id") ? m.p.at("session_id") : "");
        int row  = to_int(m.p.count("row")        ? m.p.at("row")        : "");
        int seat = to_int(m.p.count("seat")       ? m.p.at("seat")       : "");
        if (sid <= 0 || row < 1 || seat < 1) return err("BAD_REQUEST");

        auto r = db_.query(
            "SELECT se.id FROM sessions ss "
            "JOIN seats se ON se.hall_id = ss.hall_id "
            "WHERE ss.id=? AND se.row_no=? AND se.seat_no=?",
            { std::to_string(sid), std::to_string(row), std::to_string(seat) });
        if (r.empty())
            return err("NOT_FOUND", "Место не найдено");
        int seat_id = std::stoi(r[0]["id"]);

        try {
            db_.exec("INSERT INTO bookings(session_id,seat_id,user_id,status) "
                     "VALUES(?,?,?,'active')",
                     { std::to_string(sid), std::to_string(seat_id),
                       std::to_string(user->id) });
        } catch (const std::exception&) {
            return err("SEAT_TAKEN", "Место уже занято");
        }
        return ok("booking_id=" + std::to_string(db_.last_id()));
    }

    // ---------- отмена (физическое удаление) ----------
    if (m.cmd == "CANCEL") {
        if (!user) return err("AUTH_REQUIRED");
        int bid = to_int(m.p.count("booking_id") ? m.p.at("booking_id") : "");
        if (bid <= 0) return err("BAD_REQUEST");
        try {
            db_.exec("DELETE FROM bookings WHERE id=? AND user_id=?",
                     { std::to_string(bid), std::to_string(user->id) });
        } catch (const std::exception&) {
            return err("NOT_FOUND");
        }
        auto ch = db_.query("SELECT changes() AS c");
        if (ch.empty() || ch[0]["c"] == "0")
            return err("NOT_FOUND", "Бронь не найдена или не ваша");
        return ok();
    }
    if (m.cmd == "MY_BOOKINGS") {
        if (!user) return err("AUTH_REQUIRED");
        std::string body;
        for (auto& r : db_.query(
                "SELECT b.id, f.title, s.start_time, se.row_no, se.seat_no "
                "FROM bookings b "
                "JOIN sessions s ON s.id=b.session_id "
                "JOIN films f ON f.id=s.film_id "
                "JOIN seats se ON se.id=b.seat_id "
                "WHERE b.user_id=? AND b.status='active'",
                { std::to_string(user->id) }))
            body += "booking=" + r.at("id") + "~" + r.at("title") + "~" +
                    r.at("start_time") + "~" + r.at("row_no") + "~" +
                    r.at("seat_no") + "|";
        return ok("payload=" + body);
    }

    // ---------- статистика (без cancelled, не мешает ID) ----------
    if (m.cmd == "STATS") {
        if (!user || user->role != "admin") return err("AUTH_REQUIRED");

        int active = 0;
        for (auto& r : db_.query("SELECT COUNT(*) AS c FROM bookings"))
            active = std::stoi(r["c"]);

        int total_seats = 0;
        for (auto& r : db_.query(
                "SELECT COALESCE(SUM(rows_count * seats_per_row),0) AS c FROM halls"))
            total_seats = std::stoi(r["c"]);

        int films = 0, sessions = 0, halls = 0;
        for (auto& r : db_.query("SELECT COUNT(*) AS c FROM films"))
            films = std::stoi(r["c"]);
        for (auto& r : db_.query("SELECT COUNT(*) AS c FROM sessions"))
            sessions = std::stoi(r["c"]);
        for (auto& r : db_.query("SELECT COUNT(*) AS c FROM halls"))
            halls = std::stoi(r["c"]);

        int seats_taken = active;
        int seats_free  = total_seats - seats_taken;
        if (seats_free < 0) seats_free = 0;

        std::string body;
        for (auto& r : db_.query(
                "SELECT s.id, f.title, h.name AS hall, "
                "(h.rows_count * h.seats_per_row) AS total, "
                "(SELECT COUNT(*) FROM bookings b WHERE b.session_id=s.id) AS taken "
                "FROM sessions s "
                "JOIN films f ON f.id=s.film_id "
                "JOIN halls h ON h.id=s.hall_id "
                "ORDER BY s.id")) {
            int total = std::stoi(r["total"]);
            int taken = std::stoi(r["taken"]);
            int free_ = total - taken;
            body += "stat=" + r["id"] + "~" + r["title"] + "~" + r["hall"] + "~" +
                    std::to_string(total) + "~" + std::to_string(taken) + "~" +
                    std::to_string(free_) + "|";
        }

        return ok("active=" + std::to_string(active) +
                  ";seats_total=" + std::to_string(total_seats) +
                  ";seats_taken=" + std::to_string(seats_taken) +
                  ";seats_free=" + std::to_string(seats_free) +
                  ";films=" + std::to_string(films) +
                  ";sessions=" + std::to_string(sessions) +
                  ";halls=" + std::to_string(halls) +
                  ";payload=" + body);
    }

    // ---------- админ: фильмы ----------
    if (m.cmd == "ADD_FILM") {
        if (!user || user->role != "admin") return err("AUTH_REQUIRED");
        std::string title = m.p.count("title")    ? m.p.at("title")    : "";
        std::string genre = m.p.count("genre")    ? m.p.at("genre")    : "";
        std::string dur   = m.p.count("duration") ? m.p.at("duration") : "0";
        if (title.empty()) return err("BAD_REQUEST", "Пустое название");
        try {
            db_.exec("INSERT INTO films(title,genre,duration_min) VALUES(?,?,?)",
                     { title, genre, dur });
        } catch (const std::exception& e) {
            return err("SERVER_ERROR", e.what());
        }
        return ok("film_id=" + std::to_string(db_.last_id()));
    }
    if (m.cmd == "EDIT_FILM") {
        if (!user || user->role != "admin") return err("AUTH_REQUIRED");
        int id = to_int(m.p.count("id") ? m.p.at("id") : "");
        if (id <= 0) return err("BAD_REQUEST");
        std::string title = m.p.count("title")    ? m.p.at("title")    : "";
        std::string genre = m.p.count("genre")    ? m.p.at("genre")    : "";
        std::string dur   = m.p.count("duration") ? m.p.at("duration") : "0";
        try {
            db_.exec("UPDATE films SET title=?, genre=?, duration_min=? WHERE id=?",
                     { title, genre, dur, std::to_string(id) });
        } catch (const std::exception& e) {
            return err("SERVER_ERROR", e.what());
        }
        auto ch = db_.query("SELECT changes() AS c");
        if (ch.empty() || ch[0]["c"] == "0") return err("NOT_FOUND", "Фильм не найден");
        return ok();
    }
    if (m.cmd == "DEL_FILM") {
        if (!user || user->role != "admin") return err("AUTH_REQUIRED");
        int id = to_int(m.p.count("id") ? m.p.at("id") : "");
        if (id <= 0) return err("BAD_REQUEST");
        auto used = db_.query("SELECT COUNT(*) AS c FROM sessions WHERE film_id=?",
                              { std::to_string(id) });
        if (!used.empty() && used[0]["c"] != "0")
            return err("HAS_SESSIONS", "Сначала удалите сеансы этого фильма");
        try {
            db_.exec("DELETE FROM films WHERE id=?", { std::to_string(id) });
        } catch (const std::exception& e) {
            return err("SERVER_ERROR", e.what());
        }
        auto ch = db_.query("SELECT changes() AS c");
        if (ch.empty() || ch[0]["c"] == "0") return err("NOT_FOUND", "Фильм не найден");
        return ok();
    }

    // ---------- админ: сеансы ----------
    if (m.cmd == "LIST_ALL_SESSIONS") {
        if (!user || user->role != "admin") return err("AUTH_REQUIRED");
        std::string body;
        for (auto& r : db_.query(
                "SELECT s.id, f.title, s.start_time, h.name AS hall, s.price "
                "FROM sessions s JOIN films f ON f.id=s.film_id "
                "JOIN halls h ON h.id=s.hall_id"))
            body += "sess=" + r.at("id") + "~" + r.at("title") + "~" +
                    r.at("start_time") + "~" + r.at("hall") + "~" +
                    r.at("price") + "|";
        return ok("payload=" + body);
    }
    if (m.cmd == "ADD_SESSION") {
        if (!user || user->role != "admin") return err("AUTH_REQUIRED");
        std::string film  = m.p.count("film_id")    ? m.p.at("film_id")    : "";
        std::string hall  = m.p.count("hall_id")    ? m.p.at("hall_id")    : "";
        std::string time  = m.p.count("start_time") ? m.p.at("start_time") : "";
        std::string price = m.p.count("price")      ? m.p.at("price")      : "0";
        if (film.empty() || hall.empty() || time.empty())
            return err("BAD_REQUEST", "Нужны film_id, hall_id, start_time");
        try {
            db_.exec("INSERT INTO sessions(film_id,hall_id,start_time,price) "
                     "VALUES(?,?,?,?)",
                     { film, hall, time, price });
        } catch (const std::exception& e) {
            return err("SERVER_ERROR", e.what());
        }
        return ok("session_id=" + std::to_string(db_.last_id()));
    }
    if (m.cmd == "DEL_SESSION") {
        if (!user || user->role != "admin") return err("AUTH_REQUIRED");
        int id = to_int(m.p.count("id") ? m.p.at("id") : "");
        if (id <= 0) return err("BAD_REQUEST");
        auto used = db_.query(
            "SELECT COUNT(*) AS c FROM bookings WHERE session_id=? AND status='active'",
            { std::to_string(id) });
        if (!used.empty() && used[0]["c"] != "0")
            return err("HAS_BOOKINGS", "На сеанс есть активные брони");
        try {
            db_.exec("DELETE FROM sessions WHERE id=?", { std::to_string(id) });
        } catch (const std::exception& e) {
            return err("SERVER_ERROR", e.what());
        }
        auto ch = db_.query("SELECT changes() AS c");
        if (ch.empty() || ch[0]["c"] == "0") return err("NOT_FOUND", "Сеанс не найден");
        return ok();
    }

    // ---------- админ: залы ----------
    if (m.cmd == "LIST_HALLS") {
        if (!user || user->role != "admin") return err("AUTH_REQUIRED");
        std::string body;
        for (auto& r : db_.query("SELECT id,name,rows_count,seats_per_row FROM halls"))
            body += "hall=" + r.at("id") + "~" + r.at("name") + "~" +
                    r.at("rows_count") + "~" + r.at("seats_per_row") + "|";
        return ok("payload=" + body);
    }

    return err("BAD_REQUEST", "Неизвестная команда");
}
