#define main client_program_main
#include "../client/client.cpp"
#undef main
#include <cassert>
#include <iostream>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

void test_parse_kv() {
    auto values = parse_kv(
        "status=OK;role=admin;token=a=b;empty=;broken;role=buyer", ';'
    );
    assert(values.size() == 4);
    assert(values.at("status") == "OK");
    assert(values.at("role") == "buyer");
    assert(values.at("token") == "a=b");
    assert(values.at("empty").empty());
    assert(values.find("broken") == values.end());
    std::cout << "[OK] parse_kv\n";
}
void test_parse_payload() {
    const std::string payload =
        "1~Interstellar~Sci-Fi~169|"
        "2~The Matrix~Action~136";
    auto rows = parse_payload(
        payload, {"id", "title", "genre", "duration"}
    );
    assert(rows.size() == 2);
    assert(rows[0].at("id") == "1");
    assert(rows[0].at("title") == "Interstellar");
    assert(rows[0].at("genre") == "Sci-Fi");
    assert(rows[0].at("duration") == "169");
    assert(rows[1].at("id") == "2");
    assert(rows[1].at("title") == "The Matrix");
    std::cout << "[OK] parse_payload\n";
}
void test_parse_payload_with_missing_fields() {
    auto rows = parse_payload(
        "id=7~Dune~Sci-Fi|8~Arrival",
        {"id", "title", "genre", "duration"}
    );
    assert(rows.size() == 2);
    assert(rows[0].at("id") == "7");
    assert(rows[0].at("title") == "Dune");
    assert(rows[0].at("genre") == "Sci-Fi");
    assert(rows[0].find("duration") == rows[0].end());
    assert(rows[1].at("id") == "8");
    assert(rows[1].at("title") == "Arrival");
    assert(rows[1].find("genre") == rows[1].end());
    std::cout << "[OK] parse_payload: пропущенные поля\n";
}
void test_parse_payload_with_extra_fields() {
    auto rows = parse_payload(
        "|1~Film~Drama~120~extra||",
        {"id", "title", "genre", "duration"}
    );
    assert(rows.size() == 1);
    assert(rows[0].size() == 4);
    assert(rows[0].at("duration") == "120");
    std::cout << "[OK] parse_payload: лишние поля\n";
}
void test_is_ok() {
    assert(is_ok("status=OK"));
    assert(is_ok("status=OK;booking_id=15"));
    assert(!is_ok("status=ERROR;code=AUTH_REQUIRED"));
    assert(!is_ok("code=ERROR"));
    std::cout << "[OK] is_ok\n";
}
void test_call() {
    int sockets[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    const std::string request = "cmd=LIST_FILMS";
    const std::string response = "status=OK;payload=1~Film~Drama~120";
    std::thread server([&]() {
        std::string received;
        assert(recv_message(sockets[1], received));
        assert(received == request);
        assert(send_message(sockets[1], response));
    });
    std::string result = call(sockets[0], request);
    assert(result == response);
    server.join();
    close(sockets[0]);
    close(sockets[1]);
    std::cout << "[OK] call: отправка и получение данных\n";
}
int main() {
    test_parse_kv();
    test_parse_payload();
    test_parse_payload_with_missing_fields();
    test_parse_payload_with_extra_fields();
    test_is_ok();
    test_call();
    std::cout << "Все тесты client.cpp пройдены\n";
    return 0;
}
