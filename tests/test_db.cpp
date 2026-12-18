#include <gtest/gtest.h>
#include "db.h"
#include <cstdio>

class DbTest : public ::testing::Test {
protected:
    std::string path;
    std::unique_ptr<Database> db;
    void SetUp() override {
        path = "/tmp/cinema_test_" + std::to_string(::getpid()) + "_" +
               std::to_string(reinterpret_cast<uintptr_t>(this)) + ".db";
        std::remove(path.c_str());
        db = std::make_unique<Database>(path);
        db->init();
    }
    void TearDown() override {
        db.reset();
        std::remove(path.c_str());
    }
};

TEST_F(DbTest, InitCreatesDemoData) {
    auto films = db->query("SELECT COUNT(*) AS c FROM films");
    ASSERT_FALSE(films.empty());
    EXPECT_EQ(films[0]["c"], "1");            // Матрица

    auto halls = db->query("SELECT COUNT(*) AS c FROM halls");
    EXPECT_EQ(halls[0]["c"], "3");

    // 12 + 24 + 40 = 76 мест
    auto seats = db->query("SELECT COUNT(*) AS c FROM seats");
    EXPECT_EQ(seats[0]["c"], "76");

    auto sessions = db->query("SELECT COUNT(*) AS c FROM sessions");
    EXPECT_EQ(sessions[0]["c"], "3");

    auto users = db->query("SELECT COUNT(*) AS c FROM users");
    EXPECT_EQ(users[0]["c"], "2");
}

TEST_F(DbTest, InitIdempotent) {
    db->init(); // второй раз не должен дублировать демо-данные
    auto films = db->query("SELECT COUNT(*) AS c FROM films");
    EXPECT_EQ(films[0]["c"], "1");
    auto users = db->query("SELECT COUNT(*) AS c FROM users");
    EXPECT_EQ(users[0]["c"], "2");
}

TEST_F(DbTest, ExecInsertAndLastId) {
    db->exec("INSERT INTO films(title,genre,duration_min) VALUES(?,?,?)",
             {"Тест", "драма", "90"});
    EXPECT_GT(db->last_id(), 0);
    auto r = db->query("SELECT title FROM films WHERE id=?",
                       {std::to_string(db->last_id())});
    ASSERT_FALSE(r.empty());
    EXPECT_EQ(r[0]["title"], "Тест");
}

TEST_F(DbTest, UniqueActiveBookingIndex) {
    // сеанс 1, место 1 (hall 1)
    auto seat = db->query(
        "SELECT se.id FROM sessions ss JOIN seats se ON se.hall_id=ss.hall_id "
        "WHERE ss.id=1 AND se.row_no=1 AND se.seat_no=1");
    ASSERT_FALSE(seat.empty());
    std::string seat_id = seat[0]["id"];

    db->exec("INSERT INTO bookings(session_id,seat_id,user_id,status) VALUES(1,?,1,'active')",
             {seat_id});
    // повторная активная бронь того же места должна упасть
    EXPECT_THROW(
        db->exec("INSERT INTO bookings(session_id,seat_id,user_id,status) VALUES(1,?,2,'active')",
                 {seat_id}),
        std::runtime_error);

    // после отмены — можно снова
    db->exec("UPDATE bookings SET status='cancelled' WHERE session_id=1 AND seat_id=?", {seat_id});
    EXPECT_NO_THROW(
        db->exec("INSERT INTO bookings(session_id,seat_id,user_id,status) VALUES(1,?,2,'active')",
                 {seat_id}));
}

TEST_F(DbTest, SqlInjectionSafe) {
    // параметризованный запрос не должен ломаться на кавычках
    EXPECT_NO_THROW(
        db->exec("INSERT INTO films(title,genre,duration_min) VALUES(?,?,?)",
                 {"'; DROP TABLE films; --", "x", "1"}));
    auto r = db->query("SELECT COUNT(*) AS c FROM films");
    EXPECT_EQ(r[0]["c"], "2"); // таблица жива, добавлен 1 фильм
}

TEST_F(DbTest, QueryWithNoRowsReturnsEmpty) {
    auto r = db->query("SELECT * FROM films WHERE id=?", {"99999"});
    EXPECT_TRUE(r.empty());
}
