#include "../common/protocol.h"
#include <iostream>
#include <string>
#include <sstream>
#include <vector>
#include <map>
#include <tuple>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <cstring>
#include <cstdio>

static std::map<std::string, std::string> parse_kv(const std::string& s, char sep) {
    std::map<std::string, std::string> out;
    std::stringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, sep)) {
        auto eq = tok.find('=');
        if (eq == std::string::npos) continue;
        out[tok.substr(0, eq)] = tok.substr(eq + 1);
    }
    return out;
}

static std::vector<std::map<std::string, std::string>>
parse_payload(const std::string& payload, const std::vector<std::string>& keys) {
    std::vector<std::map<std::string, std::string>> rows;
    std::stringstream ss(payload);
    std::string item;
    while (std::getline(ss, item, '|')) {
        if (item.empty()) continue;
        std::vector<std::string> parts;
        std::stringstream ps(item);
        std::string part;
        while (std::getline(ps, part, '~')) parts.push_back(part);
        auto eq = parts[0].find('=');
        if (eq != std::string::npos) parts[0] = parts[0].substr(eq + 1);
        std::map<std::string, std::string> row;
        for (size_t i = 0; i < keys.size() && i < parts.size(); ++i)
            row[keys[i]] = parts[i];
        rows.push_back(std::move(row));
    }
    return rows;
}

static std::string call(int fd, const std::string& raw) {
    if (!send_message(fd, raw)) return "status=ERROR;code=NET";
    std::string resp;
    if (!recv_message(fd, resp)) return "status=ERROR;code=NET";
    return resp;
}

static bool is_ok(const std::string& r) {
    return r.find("status=OK") != std::string::npos;
}

static void show_films(int fd) {
    auto r = call(fd, "cmd=LIST_FILMS");
    if (!is_ok(r)) { std::cout << "  Ошибка: " << r << "\n"; return; }
    auto kv = parse_kv(r, ';');
    auto rows = parse_payload(kv["payload"], {"id", "title", "genre", "duration"});
    std::cout << "  ┌────┬─────────────────────┬──────────────┬────────────┐\n";
    std::cout << "  │ ID │ Название            │ Жанр         │ Мин        │\n";
    std::cout << "  ├────┼─────────────────────┼──────────────┼────────────┤\n";
    for (auto& row : rows)
        printf("  │ %-2s │ %-19s │ %-12s │ %-10s │\n",
               row["id"].c_str(), row["title"].c_str(),
               row["genre"].c_str(), row["duration"].c_str());
    std::cout << "  └────┴─────────────────────┴──────────────┴────────────┘\n";
}

static void show_sessions(int fd) {
    auto r = call(fd, "cmd=LIST_SESSIONS");
    if (!is_ok(r)) { std::cout << "  Ошибка: " << r << "\n"; return; }
    auto kv = parse_kv(r, ';');
    auto rows = parse_payload(kv["payload"], {"id", "title", "time", "hall", "price"});
    std::cout << "  ┌────┬─────────────────────┬─────────────────────┬──────────┬────────┐\n";
    std::cout << "  │ ID │ Фильм               │ Дата и время        │ Зал      │ Цена   │\n";
    std::cout << "  ├────┼─────────────────────┼─────────────────────┼──────────┼────────┤\n";
    for (auto& row : rows) {
        std::string price = row["price"];
        auto dot = price.find('.');
        if (dot != std::string::npos && price.size() > dot + 3)
            price = price.substr(0, dot + 3);
        printf("  │ %-2s │ %-19s │ %-19s │ %-8s │ %-6s │\n",
               row["id"].c_str(), row["title"].c_str(),
               row["time"].c_str(), row["hall"].c_str(), price.c_str());
    }
    std::cout << "  └────┴─────────────────────┴─────────────────────┴──────────┴────────┘\n";
}

static void show_seats(int fd) {
    std::cout << "  ID сеанса: ";
    int sid; std::cin >> sid;
    auto r = call(fd, "cmd=GET_SEATS;session_id=" + std::to_string(sid));
    if (!is_ok(r)) { std::cout << "  Ошибка: " << r << "\n"; return; }
    auto kv = parse_kv(r, ';');
    auto rows = parse_payload(kv["payload"], {"id", "row", "seat", "taken"});

    std::map<int, std::vector<std::pair<int,bool>>> by_row;
    for (auto& row : rows) {
        int rn = std::stoi(row["row"]);
        int sn = std::stoi(row["seat"]);
        bool taken = row["taken"] == "1";
        by_row[rn].push_back({sn, taken});
    }
    std::cout << "  Формат: [ряд-место]   Свободно: [ ]   Занято: [X]\n";
    for (auto& [rn, seats] : by_row) {
        printf("  Ряд %d: ", rn);
        for (auto& [sn, taken] : seats)
            printf("[%s%d-%d] ", taken ? "X" : " ", rn, sn);
        std::cout << "\n";
    }
}

static void do_book(int fd) {
    int sid, row, seat;
    std::cout << "  ID сеанса: "; std::cin >> sid;
    std::cout << "  Ряд:       "; std::cin >> row;
    std::cout << "  Место:     "; std::cin >> seat;
    auto r = call(fd, "cmd=BOOK;session_id=" + std::to_string(sid) +
                       ";row=" + std::to_string(row) +
                       ";seat=" + std::to_string(seat));
    if (is_ok(r)) {
        auto kv = parse_kv(r, ';');
        std::cout << "  ✓ Бронь создана, номер: " << kv["booking_id"] << "\n";
    } else if (r.find("SEAT_TAKEN") != std::string::npos) {
        std::cout << "  ✗ Это место уже занято\n";
    } else if (r.find("NOT_FOUND") != std::string::npos) {
        std::cout << "  ✗ Такого места нет в этом зале\n";
    } else if (r.find("AUTH_REQUIRED") != std::string::npos) {
        std::cout << "  ✗ Нужно войти\n";
    } else {
        std::cout << "  ✗ Ошибка: " << r << "\n";
    }
}

static void show_my(int fd) {
    auto r = call(fd, "cmd=MY_BOOKINGS");
    if (!is_ok(r)) { std::cout << "  Ошибка: " << r << "\n"; return; }
    auto kv = parse_kv(r, ';');
    auto rows = parse_payload(kv["payload"], {"id", "title", "time", "row", "seat"});
    if (rows.empty()) { std::cout << "  У вас нет активных броней.\n"; return; }
    std::cout << "  ┌────────┬─────────────────────┬─────────────────────┬───────┬───────┐\n";
    std::cout << "  │ Бронь  │ Фильм               │ Время               │ Ряд   │ Место │\n";
    std::cout << "  ├────────┼─────────────────────┼─────────────────────┼───────┼───────┤\n";
    for (auto& row : rows)
        printf("  │ %-6s │ %-19s │ %-19s │ %-5s │ %-5s │\n",
               row["id"].c_str(), row["title"].c_str(), row["time"].c_str(),
               row["row"].c_str(), row["seat"].c_str());
    std::cout << "  └────────┴─────────────────────┴─────────────────────┴───────┴───────┘\n";
}

static void do_cancel(int fd) {
    std::cout << "  ID брони: ";
    int bid; std::cin >> bid;
    auto r = call(fd, "cmd=CANCEL;booking_id=" + std::to_string(bid));
    if (is_ok(r)) std::cout << "  ✓ Бронь отменена\n";
    else if (r.find("NOT_FOUND") != std::string::npos)
        std::cout << "  ✗ Бронь не найдена или не ваша\n";
    else std::cout << "  ✗ Ошибка: " << r << "\n";
}

static void show_stats(int fd, bool is_admin) {
    if (!is_admin) {
        std::cout << "  ✗ Статистика доступна только администратору\n";
        return;
    }
    auto r = call(fd, "cmd=STATS");
    if (!is_ok(r)) { std::cout << "  Ошибка: " << r << "\n"; return; }
    auto kv = parse_kv(r, ';');

    std::cout << "  ┌────────────────────────────┬──────────┐\n";
    std::cout << "  │ Показатель                 │ Значение │\n";
    std::cout << "  ├────────────────────────────┼──────────┤\n";
    printf("  │ Активных броней            │ %-8s │\n", kv["active"].c_str());
    printf("  │ Всего мест (все залы)      │ %-8s │\n", kv["seats_total"].c_str());
    printf("  │ Занято                     │ %-8s │\n", kv["seats_taken"].c_str());
    printf("  │ Свободно (глобально)       │ %-8s │\n", kv["seats_free"].c_str());
    printf("  │ Фильмов                    │ %-8s │\n", kv["films"].c_str());
    printf("  │ Сеансов                    │ %-8s │\n", kv["sessions"].c_str());
    printf("  │ Залов                      │ %-8s │\n", kv["halls"].c_str());
    std::cout << "  └────────────────────────────┴──────────┘\n";

    auto rows = parse_payload(kv["payload"], {"id", "title", "hall", "total", "taken", "free"});
    if (!rows.empty()) {
        std::cout << "\n  По сеансам:\n";
        std::cout << "  ┌────┬─────────────────────┬──────────┬───────┬────────┬──────────┐\n";
        std::cout << "  │ ID │ Фильм               │ Зал      │ Всего │ Занято │ Свободно │\n";
        std::cout << "  ├────┼─────────────────────┼──────────┼───────┼────────┼──────────┤\n";
        for (auto& row : rows)
            printf("  │ %-2s │ %-19s │ %-8s │ %-5s │ %-6s │ %-8s │\n",
                   row["id"].c_str(), row["title"].c_str(), row["hall"].c_str(),
                   row["total"].c_str(), row["taken"].c_str(), row["free"].c_str());
        std::cout << "  └────┴─────────────────────┴──────────┴───────┴────────┴──────────┘\n";
    }
}

static void admin_add_film(int fd) {
    std::string title, genre;
    int dur;
    std::cout << "  Название: "; std::cin.ignore(); std::getline(std::cin, title);
    std::cout << "  Жанр:     "; std::getline(std::cin, genre);
    std::cout << "  Минут:    "; std::cin >> dur;
    auto r = call(fd, "cmd=ADD_FILM;title=" + title +
                       ";genre=" + genre +
                       ";duration=" + std::to_string(dur));
    if (is_ok(r)) {
        auto kv = parse_kv(r, ';');
        std::cout << "  ✓ Фильм добавлен, id=" << kv["film_id"] << "\n";
    } else {
        std::cout << "  ✗ Ошибка: " << r << "\n";
    }
}

static void admin_edit_film(int fd) {
    int id, dur;
    std::string title, genre;
    std::cout << "  ID фильма: "; std::cin >> id;
    std::cout << "  Новое название: "; std::cin.ignore(); std::getline(std::cin, title);
    std::cout << "  Новый жанр:     "; std::getline(std::cin, genre);
    std::cout << "  Новое минут:    "; std::cin >> dur;
    auto r = call(fd, "cmd=EDIT_FILM;id=" + std::to_string(id) +
                       ";title=" + title + ";genre=" + genre +
                       ";duration=" + std::to_string(dur));
    if (is_ok(r)) std::cout << "  ✓ Изменено\n";
    else          std::cout << "  ✗ Ошибка: " << r << "\n";
}

static void admin_del_film(int fd) {
    int id;
    std::cout << "  ID фильма для удаления: "; std::cin >> id;
    auto r = call(fd, "cmd=DEL_FILM;id=" + std::to_string(id));
    if (is_ok(r)) std::cout << "  ✓ Удалено\n";
    else if (r.find("HAS_SESSIONS") != std::string::npos)
        std::cout << "  ✗ Нельзя удалить: сначала удалите сеансы этого фильма\n";
    else std::cout << "  ✗ Ошибка: " << r << "\n";
}

static void admin_list_all_sessions(int fd) {
    auto r = call(fd, "cmd=LIST_ALL_SESSIONS");
    if (!is_ok(r)) { std::cout << "  Ошибка: " << r << "\n"; return; }
    auto kv = parse_kv(r, ';');
    auto rows = parse_payload(kv["payload"], {"id", "title", "time", "hall", "price"});
    if (rows.empty()) { std::cout << "  Сеансов нет.\n"; return; }
    std::cout << "  ┌────┬─────────────────────┬─────────────────────┬──────────┬────────┐\n";
    std::cout << "  │ ID │ Фильм               │ Дата и время        │ Зал      │ Цена   │\n";
    std::cout << "  ├────┼─────────────────────┼─────────────────────┼──────────┼────────┤\n";
    for (auto& row : rows) {
        std::string price = row["price"];
        auto dot = price.find('.');
        if (dot != std::string::npos && price.size() > dot + 3)
            price = price.substr(0, dot + 3);
        printf("  │ %-2s │ %-19s │ %-19s │ %-8s │ %-6s │\n",
               row["id"].c_str(), row["title"].c_str(),
               row["time"].c_str(), row["hall"].c_str(), price.c_str());
    }
    std::cout << "  └────┴─────────────────────┴─────────────────────┴──────────┴────────┘\n";
}

static void admin_add_session(int fd) {
    int film, hall;
    std::string time;
    double price;
    std::cout << "  ID фильма: ";  std::cin >> film;
    std::cout << "  ID зала:   ";  std::cin >> hall;
    std::cout << "  Начало (YYYY-MM-DD HH:MM): ";
    std::cin.ignore(); std::getline(std::cin, time);
    std::cout << "  Цена:      "; std::cin >> price;
    auto r = call(fd, "cmd=ADD_SESSION;film_id=" + std::to_string(film) +
                       ";hall_id=" + std::to_string(hall) +
                       ";start_time=" + time +
                       ";price=" + std::to_string(price));
    if (is_ok(r)) {
        auto kv = parse_kv(r, ';');
        std::cout << "  ✓ Сеанс добавлен, id=" << kv["session_id"] << "\n";
    } else {
        std::cout << "  ✗ Ошибка: " << r << "\n";
    }
}

static void admin_del_session(int fd) {
    int id;
    std::cout << "  ID сеанса для удаления: "; std::cin >> id;
    auto r = call(fd, "cmd=DEL_SESSION;id=" + std::to_string(id));
    if (is_ok(r)) std::cout << "  ✓ Сеанс удалён\n";
    else if (r.find("HAS_BOOKINGS") != std::string::npos)
        std::cout << "  ✗ На сеанс есть активные брони — сначала отмените их\n";
    else std::cout << "  ✗ Ошибка: " << r << "\n";
}

int main() {
    std::cout << "1. Вход\n2. Регистрация\n> ";
    int mode; std::cin >> mode;

    std::string login, pass;
    std::cout << "Логин: ";  std::cin >> login;
    std::cout << "Пароль: "; std::cin >> pass;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(9000);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) < 0) {
        perror("connect"); return 1;
    }

    std::string r;

    if (mode == 2) {
        r = call(fd, "cmd=REGISTER;login=" + login + ";password=" + pass);
        if (is_ok(r)) {
            std::cout << "✓ Регистрация успешна. Теперь войдите (пункт 1).\n";
        } else if (r.find("LOGIN_TAKEN") != std::string::npos) {
            std::cout << "✗ Логин уже занят\n";
        } else if (r.find("BAD_REQUEST") != std::string::npos) {
            std::cout << "✗ Логин минимум 3 символа и пароль не пустой\n";
        } else {
            std::cout << "✗ Ошибка: " << r << "\n";
        }
        close(fd);
        return 0;
    }

    r = call(fd, "cmd=LOGIN;login=" + login + ";password=" + pass);
    if (!is_ok(r)) {
        std::cout << "Ошибка входа (неверный логин или пароль)\n";
        return 0;
    }
    auto kv = parse_kv(r, ';');
    std::string role = kv["role"];
    bool is_admin = (role == "admin");
    std::cout << "\nВы вошли как " << (is_admin ? "АДМИНИСТРАТОР" : "ПОКУПАТЕЛЬ")
              << " (" << login << ")\n";
    if (is_admin)
        std::cout << "Доступно: просмотр, бронь, отмена, статистика, управление фильмами и сеансами.\n";
    else
        std::cout << "Доступно: просмотр, бронь, отмена, свои брони. Остальное — только админ.\n";

    while (true) {
        std::cout << "\n=== Меню ===\n"
                     "1. Фильмы\n"
                     "2. Сеансы\n"
                     "3. Места сеанса\n"
                     "4. Забронировать\n"
                     "5. Мои брони\n"
                     "6. Отменить бронь\n"
                     "7. Статистика (админ)\n";
        if (is_admin)
            std::cout << "8. Добавить фильм\n"
                         "9. Изменить фильм\n"
                         "10. Удалить фильм\n"
                         "11. Все сеансы (админ)\n"
                         "12. Добавить сеанс\n"
                         "13. Удалить сеанс\n";
        std::cout << "0. Выход\n> ";

        int ch; std::cin >> ch;
        if (ch == 0) break;
        switch (ch) {
            case 1: show_films(fd); break;
            case 2: show_sessions(fd); break;
            case 3: show_seats(fd); break;
            case 4: do_book(fd); break;
            case 5: show_my(fd); break;
            case 6: do_cancel(fd); break;
            case 7: show_stats(fd, is_admin); break;
            case 8:
                if (is_admin) admin_add_film(fd);
                else std::cout << "  ✗ Только для администратора\n";
                break;
            case 9:
                if (is_admin) admin_edit_film(fd);
                else std::cout << "  ✗ Только для администратора\n";
                break;
            case 10:
                if (is_admin) admin_del_film(fd);
                else std::cout << "  ✗ Только для администратора\n";
                break;
            case 11:
                if (is_admin) admin_list_all_sessions(fd);
                else std::cout << "  ✗ Только для администратора\n";
                break;
            case 12:
                if (is_admin) admin_add_session(fd);
                else std::cout << "  ✗ Только для администратора\n";
                break;
            case 13:
                if (is_admin) admin_del_session(fd);
                else std::cout << "  ✗ Только для администратора\n";
                break;
            default: std::cout << "  Нет такого пункта\n";
        }
    }
    close(fd);
    std::cout << "До свидания!\n";
    return 0;
}