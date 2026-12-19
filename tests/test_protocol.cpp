#include <catch2/catch_test_macros.hpp>
#include "../common/protocol.h"
#include <thread>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

static bool roundtrip(const std::string& msg, std::string& received) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) return false;

    bool recv_ok = false;
    std::thread receiver([&]() {
        recv_ok = recv_message(sv[1], received);
    });

    bool send_ok = send_message(sv[0], msg);
    receiver.join();

    close(sv[0]);
    close(sv[1]);
    return send_ok && recv_ok;
}

TEST_CASE("простое сообщение", "[protocol]") {
    std::string received;
    REQUIRE(roundtrip("cmd=LIST_FILMS", received));
    CHECK(received == "cmd=LIST_FILMS");
}

TEST_CASE("пустое сообщение", "[protocol]") {
    std::string received;
    REQUIRE(roundtrip("", received));
    CHECK(received == "");
}

TEST_CASE("длинное сообщение (10 КБ)", "[protocol]") {
    std::string big(10000, 'A');
    std::string received;
    REQUIRE(roundtrip(big, received));
    CHECK(received == big);
}

TEST_CASE("кириллица и разделители", "[protocol]") {
    std::string msg = "cmd=ADD_FILM;title=Матрица;genre=фантастика";
    std::string received;
    REQUIRE(roundtrip(msg, received));
    CHECK(received == msg);
}

TEST_CASE("два сообщения подряд — границы сохранены", "[protocol]") {
    int sv[2];
    REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    std::thread sender([&]() {
        send_message(sv[0], "first");
        send_message(sv[0], "second");
    });

    std::string m1, m2;
    bool ok1 = recv_message(sv[1], m1);
    bool ok2 = recv_message(sv[1], m2);
    sender.join();

    CHECK(ok1);
    CHECK(ok2);
    CHECK(m1 == "first");
    CHECK(m2 == "second");

    close(sv[0]);
    close(sv[1]);
}

TEST_CASE("обрыв соединения — recv_message возвращает false", "[protocol]") {
    int sv[2];
    REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    close(sv[0]);      
    std::string out;
    bool ok = recv_message(sv[1], out);
    CHECK_FALSE(ok);

    close(sv[1]);
}

TEST_CASE("длина > 1 МБ — отклонено", "[protocol]") {
    int sv[2];
    REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    uint32_t huge = htonl(2 * 1024 * 1024);
    send_all(sv[0], reinterpret_cast<char*>(&huge), sizeof(huge));

    std::string out;
    bool ok = recv_message(sv[1], out);
    CHECK_FALSE(ok);

    close(sv[0]);
    close(sv[1]);
}