#include "../common/protocol.h"
#include "db.h"
#include "logic.h"
#include <iostream>
#include <thread>
#include <optional>
#include <netinet/in.h>

static void client_loop(int fd, Database& db, Logic& logic) {
    std::optional<User> user;
    std::string raw;
    while (recv_message(fd, raw)) {
        Message m = Message::parse(raw);
        std::string resp;
        if (m.cmd == "LOGIN") {
            auto rows = db.query("SELECT id, role FROM users WHERE login=? AND password=?",
                                 { m.p.count("login") ? m.p["login"] : "",
                                   m.p.count("password") ? m.p["password"] : "" });
            if (!rows.empty()) {
                user = User{ std::stoi(rows[0]["id"]), rows[0]["role"] };
                resp = "status=OK;role=" + user->role;
            } else {
                resp = "status=ERROR;code=AUTH_REQUIRED;message=Неверный логин/пароль";
            }
        } else {
            resp = logic.handle(m, user);
        }
        if (!send_message(fd, resp)) break;
    }
    close(fd);
}

int main() {
    Database db("cinema.db");
    db.init();
    Logic logic(db);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(9000);
    if (bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        perror("bind"); return 1;
    }
    listen(srv, 50);
    std::cout << "Сервер слушает 0.0.0.0:9000\n";

    while (true) {
        sockaddr_in cli{};
        socklen_t len = sizeof(cli);
        int cfd = accept(srv, reinterpret_cast<sockaddr*>(&cli), &len);
        if (cfd < 0) continue;
        std::thread(client_loop, cfd, std::ref(db), std::ref(logic)).detach();
    }
    close(srv);
}
