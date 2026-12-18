#include "../common/protocol.h"
#include <cassert>
#include <iostream>
#include <thread>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

static void roundtrip(const std::string& msg, const std::string& label) {
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    std::string received;
    std::thread receiver([&]() {
        bool ok = recv_message(sv[1], received);
        assert(ok);
    });

    bool sent = send_message(sv[0], msg);
    assert(sent);

    receiver.join();
    assert(received == msg);
    std::cout << "[OK] " << label << "\n";

    close(sv[0]);
    close(sv[1]);
}

int main() {
    roundtrip("cmd=LIST_FILMS", "простое сообщение");

    roundtrip("", "пустое сообщение");

    std::string big(10000, 'A');
    roundtrip(big, "длинное сообщение (10 КБ)");

    roundtrip("cmd=ADD_FILM;title=Матрица;genre=фантастика", "кириллица и разделители");

    {
        int sv[2];
        assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

        std::thread sender([&]() {
            send_message(sv[0], "first");
            send_message(sv[0], "second");
        });

        std::string m1, m2;
        assert(recv_message(sv[1], m1));
        assert(recv_message(sv[1], m2));
        assert(m1 == "first");
        assert(m2 == "second");
        sender.join();
        std::cout << "[OK] два сообщения подряд — границы сохранены\n";

        close(sv[0]);
        close(sv[1]);
    }

    {
        int sv[2];
        assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
        close(sv[0]);          
        std::string out;
        bool ok = recv_message(sv[1], out);
        assert(!ok);
        std::cout << "[OK] обрыв соединения — recv_message вернул false\n";
        close(sv[1]);
    }


    {
        int sv[2];
        assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

        uint32_t huge = htonl(2 * 1024 * 1024);
        send_all(sv[0], reinterpret_cast<char*>(&huge), sizeof(huge));

        std::string out;
        bool ok = recv_message(sv[1], out);
        assert(!ok);
        std::cout << "[OK] длина > 1 МБ — отклонено\n";

        close(sv[0]);
        close(sv[1]);
    }

    std::cout << "Все тесты протокола прошли\n";
    return 0;
}