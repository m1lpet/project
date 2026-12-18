#include <gtest/gtest.h>
#include "logic.h"
#include <cstdio>
#include <unistd.h>

class LogicTest : public ::testing::Test {
protected:
    std::string path;
    std::unique_ptr<Database> db;
    std::unique_ptr<Logic> logic;
    std::optional<User> user;   // по умолчанию не залогинен

    void SetUp() override {
        path = "/tmp/cinema_logic_" + std::to_string(::getpid()) + "_" +
               std::to_string(reinterpret_cast<uintptr_t>(this)) + ".db";
        std::remove(path.c_str());
        db = std::make_unique<Database>(path);
        db->init();
        logic = std::make_unique<Logic>(*db);
        user.reset();
    }
    void TearDown() override {
        logic.reset();
        db.reset();
        std::remove(path.c_str());
    }

    std::string run(const std::string& raw) {
        Message m = Message::parse(raw);
        return logic->handle(m, user);
    }

    void loginAs(const std::string& login, const std::string& pass) {
        auto rows = db->query(
            "SELECT id, role FROM users WHERE login=? AND password=?",
            {login, pass});
        ASSERT_FALSE(rows.empty()) << "нет пользователя " << login;
        user = User{ std::stoi(rows[0]["id"]), rows[0]["role"] };
    }

    // безопасно достать id из ответа вида "...key=123..."
    static int extract_id(const std::string& resp, const std::string& key) {
        auto pos = resp.find(key);
        if (pos == std::string::npos) return -1;
        return std::stoi(resp.substr(pos + key.size()));
    }
};

// ---------------- REGISTER ----------------

TEST_F(LogicTest, RegisterOk) {
    auto r = run("cmd=REGISTER;login=alice;password=secret");
    EXPECT_NE(r.find("status=OK"), std::string::npos);
    EXPECT_NE(r.find("user_id="), std::string::npos);
}

TEST_F(LogicTest, RegisterShortLoginRejected) {
    auto r = run("cmd=REGISTER;login=ab;password=secret");
    EXPECT_NE(r.find("code=BAD_REQUEST"), std::string::npos);
}

TEST_F(LogicTest, RegisterEmptyFieldsRejected) {
    EXPECT_NE(run("cmd=REGISTER;login=;password=x").find("BAD_REQUEST"), std::string::npos);
    EXPECT_NE(run("cmd=REGISTER;login=abc").find("BAD_REQUEST"), std::string::npos);
}

TEST_F(LogicTest, RegisterDuplicateLogin) {
    run("cmd=REGISTER;login=bob;password=p1");
    auto r = run("cmd=REGISTER;login=bob;password=p2");
    EXPECT_NE(r.find("code=LOGIN_TAKEN"), std::string::npos);
}

// ---------------- LIST_FILMS / LIST_SESSIONS / GET_SEATS ----------------

TEST_F(LogicTest, ListFilmsReturnsDemoFilm) {
    auto r = run("cmd=LIST_FILMS");
    EXPECT_NE(r.find("status=OK"), std::string::npos);
    EXPECT_NE(r.find("Матрица"), std::string::npos);
}

TEST_F(LogicTest, ListSessionsReturnsThree) {
    auto r = run("cmd=LIST_SESSIONS");
    size_t count = 0, pos = 0;
    while ((pos = r.find("sess=", pos)) != std::string::npos) { ++count; ++pos; }
    EXPECT_EQ(count, 3u);
}

TEST_F(LogicTest, GetSeatsReturnsAllSeatsForHall1) {
    auto r = run("cmd=GET_SEATS;session_id=1");
    EXPECT_NE(r.find("status=OK"), std::string::npos);
    size_t count = 0, pos = 0;
    while ((pos = r.find("seat=", pos)) != std::string::npos) { ++count; ++pos; }
    EXPECT_EQ(count, 12u); // Зал 1: 3×4
}

TEST_F(LogicTest, GetSeatsBadSessionId) {
    EXPECT_NE(run("cmd=GET_SEATS;session_id=abc").find("BAD_REQUEST"), std::string::npos);
    EXPECT_NE(run("cmd=GET_SEATS").find("BAD_REQUEST"), std::string::npos);
}

TEST_F(LogicTest, GetSeatsZeroSessionIdRejected) {
    auto r = run("cmd=GET_SEATS;session_id=0");
    EXPECT_NE(r.find("BAD_REQUEST"), std::string::npos);
}

TEST_F(LogicTest, GetSeatsMarksTakenAfterBook) {
    loginAs("user", "user");
    auto b = run("cmd=BOOK;session_id=1;row=1;seat=1");
    ASSERT_NE(b.find("status=OK"), std::string::npos);
    auto r = run("cmd=GET_SEATS;session_id=1");
    // формат: seat=<id>~<row>~<seat>~<taken>|
    EXPECT_NE(r.find("seat=1~1~1~1|"), std::string::npos);
}

// ---------------- BOOK / CANCEL / MY_BOOKINGS ----------------

TEST_F(LogicTest, BookRequiresAuth) {
    auto r = run("cmd=BOOK;session_id=1;row=1;seat=1");
    EXPECT_NE(r.find("code=AUTH_REQUIRED"), std::string::npos);
}

TEST_F(LogicTest, BookAndCancelFlow) {
    loginAs("user", "user");
    auto b = run("cmd=BOOK;session_id=1;row=1;seat=1");
    ASSERT_NE(b.find("status=OK"), std::string::npos);
    int bid = extract_id(b, "booking_id=");
    ASSERT_GT(bid, 0);

    auto my = run("cmd=MY_BOOKINGS");
    EXPECT_NE(my.find("booking="), std::string::npos);
    EXPECT_NE(my.find("~1~1|"), std::string::npos); // row=1, seat=1

    auto c = run("cmd=CANCEL;booking_id=" + std::to_string(bid));
    EXPECT_NE(c.find("status=OK"), std::string::npos);

    auto my2 = run("cmd=MY_BOOKINGS");
    EXPECT_EQ(my2.find("booking="), std::string::npos); // броней нет
}

TEST_F(LogicTest, DoubleBookSameSeatFails) {
    loginAs("user", "user");
    run("cmd=BOOK;session_id=1;row=1;seat=1");
    auto r = run("cmd=BOOK;session_id=1;row=1;seat=1");
    EXPECT_NE(r.find("code=SEAT_TAKEN"), std::string::npos);
}

TEST_F(LogicTest, BookNonExistentSeat) {
    loginAs("user", "user");
    auto r = run("cmd=BOOK;session_id=1;row=99;seat=99");
    EXPECT_NE(r.find("code=NOT_FOUND"), std::string::npos);
}

TEST_F(LogicTest, BookNonExistentSession) {
    loginAs("user", "user");
    auto r = run("cmd=BOOK;session_id=999;row=1;seat=1");
    EXPECT_NE(r.find("code=NOT_FOUND"), std::string::npos);
}

TEST_F(LogicTest, BookZeroSessionIdRejected) {
    loginAs("user", "user");
    auto r = run("cmd=BOOK;session_id=0;row=1;seat=1");
    EXPECT_NE(r.find("BAD_REQUEST"), std::string::npos);
}

TEST_F(LogicTest, CancelForeignBookingFails) {
    loginAs("user", "user");
    auto b = run("cmd=BOOK;session_id=1;row=1;seat=1");
    int bid = extract_id(b, "booking_id=");

    loginAs("admin", "admin");
    auto c = run("cmd=CANCEL;booking_id=" + std::to_string(bid));
    EXPECT_NE(c.find("code=NOT_FOUND"), std::string::npos);
}

TEST_F(LogicTest, CancelZeroBookingIdRejected) {
    loginAs("user", "user");
    auto r = run("cmd=CANCEL;booking_id=0");
    EXPECT_NE(r.find("BAD_REQUEST"), std::string::npos);
}

// ---------------- STATS ----------------

TEST_F(LogicTest, StatsRequiresAdmin) {
    loginAs("user", "user");
    auto r = run("cmd=STATS");
    EXPECT_NE(r.find("code=AUTH_REQUIRED"), std::string::npos);
}

TEST_F(LogicTest, StatsCountsCorrectly) {
    loginAs("user", "user");
    auto b1 = run("cmd=BOOK;session_id=1;row=1;seat=1");
    auto b2 = run("cmd=BOOK;session_id=1;row=1;seat=2");
    ASSERT_NE(b2.find("status=OK"), std::string::npos);
    int id1 = extract_id(b1, "booking_id=");
    auto c = run("cmd=CANCEL;booking_id=" + std::to_string(id1));
    ASSERT_NE(c.find("status=OK"), std::string::npos);

    loginAs("admin", "admin");
    auto r = run("cmd=STATS");
    EXPECT_NE(r.find("status=OK"), std::string::npos);
    EXPECT_NE(r.find("active=1"), std::string::npos);
    EXPECT_NE(r.find("seats_taken=1"), std::string::npos);
}
// ---------------- админ: фильмы ----------------

TEST_F(LogicTest, AddFilmRequiresAdmin) {
    loginAs("user", "user");
    EXPECT_NE(run("cmd=ADD_FILM;title=X;genre=Y;duration=10")
                  .find("AUTH_REQUIRED"), std::string::npos);
}

TEST_F(LogicTest, AddEditDeleteFilm) {
    loginAs("admin", "admin");
    auto a = run("cmd=ADD_FILM;title=Интерстеллар;genre=фантастика;duration=169");
    ASSERT_NE(a.find("status=OK"), std::string::npos);
    int fid = extract_id(a, "film_id=");

    auto e = run("cmd=EDIT_FILM;id=" + std::to_string(fid) +
                 ";title=Интерстеллар 2;genre=фантастика;duration=170");
    EXPECT_NE(e.find("status=OK"), std::string::npos);

    auto d = run("cmd=DEL_FILM;id=" + std::to_string(fid));
    EXPECT_NE(d.find("status=OK"), std::string::npos);

    auto d2 = run("cmd=DEL_FILM;id=" + std::to_string(fid));
    EXPECT_NE(d2.find("NOT_FOUND"), std::string::npos);
}

TEST_F(LogicTest, DeleteFilmWithSessionsRejected) {
    loginAs("admin", "admin");
    auto d = run("cmd=DEL_FILM;id=1"); // у Матрицы есть сеансы
    EXPECT_NE(d.find("code=HAS_SESSIONS"), std::string::npos);
}

// ---------------- админ: сеансы ----------------

TEST_F(LogicTest, AddSessionAndDelete) {
    loginAs("admin", "admin");
    auto a = run("cmd=ADD_SESSION;film_id=1;hall_id=1;"
                 "start_time=2025-02-01 12:00;price=300");
    ASSERT_NE(a.find("status=OK"), std::string::npos);
    int sid = extract_id(a, "session_id=");

    auto d = run("cmd=DEL_SESSION;id=" + std::to_string(sid));
    EXPECT_NE(d.find("status=OK"), std::string::npos);
}

TEST_F(LogicTest, DeleteSessionWithActiveBookingRejected) {
    loginAs("user", "user");
    run("cmd=BOOK;session_id=1;row=1;seat=1");

    loginAs("admin", "admin");
    auto d = run("cmd=DEL_SESSION;id=1");
    EXPECT_NE(d.find("code=HAS_BOOKINGS"), std::string::npos);
}

TEST_F(LogicTest, AddSessionMissingFields) {
    loginAs("admin", "admin");
    EXPECT_NE(run("cmd=ADD_SESSION;film_id=1").find("BAD_REQUEST"), std::string::npos);
}

// ---------------- админ: залы ----------------

TEST_F(LogicTest, ListHallsRequiresAdmin) {
    loginAs("user", "user");
    EXPECT_NE(run("cmd=LIST_HALLS").find("AUTH_REQUIRED"), std::string::npos);
}

TEST_F(LogicTest, ListHallsReturnsThree) {
    loginAs("admin", "admin");
    auto r = run("cmd=LIST_HALLS");
    size_t count = 0, pos = 0;
    while ((pos = r.find("hall=", pos)) != std::string::npos) { ++count; ++pos; }
    EXPECT_EQ(count, 3u);
    EXPECT_NE(r.find("Зал 1~3~4"), std::string::npos);
}

// ---------------- неизвестная команда ----------------

TEST_F(LogicTest, UnknownCommand) {
    auto r = run("cmd=FOO_BAR");
    EXPECT_NE(r.find("code=BAD_REQUEST"), std::string::npos);
}

TEST_F(LogicTest, UnknownCommandVariants) {
    EXPECT_NE(run("cmd=book").find("BAD_REQUEST"), std::string::npos);
    EXPECT_NE(run("garbage").find("BAD_REQUEST"), std::string::npos);
    EXPECT_NE(run("cmd=").find("BAD_REQUEST"), std::string::npos);
    EXPECT_NE(run("cmd=LIST_FILMS ").find("BAD_REQUEST"), std::string::npos);
}
