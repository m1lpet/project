#include "../server/logic.h"
#include <cassert>
#include <iostream>
#include <cstdio>

int main() {
    std::remove("test.db");
    Database db("test.db");
    db.init();                 // <-- схема + демо-данные; seed_demo() больше нет
    Logic logic(db);

    std::optional<User> buyer = User{2, "buyer"};
    std::optional<User> admin = User{1, "admin"};

    // 1. двойное бронирование
    auto r1 = logic.handle(Message::parse("cmd=BOOK;session_id=1;seat_id=1"), buyer);
    auto r2 = logic.handle(Message::parse("cmd=BOOK;session_id=1;seat_id=1"), buyer);
    assert(r1.find("status=OK") != std::string::npos);
    assert(r2.find("code=SEAT_TAKEN") != std::string::npos);
    std::cout << "[OK] двойное бронирование\n";

    // 2. отмена освобождает место
    int bid = 0;
    {
        auto pos = r1.find("booking_id=");
        bid = std::stoi(r1.substr(pos + 11));
    }
    logic.handle(Message::parse("cmd=CANCEL;booking_id=" + std::to_string(bid)), buyer);
    auto r3 = logic.handle(Message::parse("cmd=BOOK;session_id=1;seat_id=1"), buyer);
    assert(r3.find("status=OK") != std::string::npos);
    std::cout << "[OK] отмена освобождает место\n";

    // 3. STATS только админ
    auto r4 = logic.handle(Message::parse("cmd=STATS"), buyer);
    auto r5 = logic.handle(Message::parse("cmd=STATS"), admin);
    assert(r4.find("AUTH_REQUIRED") != std::string::npos);
    assert(r5.find("status=OK") != std::string::npos);
    std::cout << "[OK] STATS только админ\n";

    std::remove("test.db");
    std::cout << "Все тесты прошли\n";
    return 0;
}