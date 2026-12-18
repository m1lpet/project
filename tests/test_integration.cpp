#include <gtest/gtest.h>
#include "db.h"
#include "logic.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <atomic>
#include <unistd.h>
#include <chrono>

static bool send_message(int fd, const std::string& s) {
    uint32_t len = htonl(s.size());
    if (send(fd, &len, 4, 0) != 4) return false;
    size_t off = 0;
    while (off < s.size()) {
        ssize_t n = send(fd, s.data() + off, s.size() - off, 0);
        if (n <= 0) return false;
        off += n;
    }
    return true;
}
static bool recv_message(int fd, std::string& out) {
    uint32_t len;
    if (recv(fd, &len, 4, MSG_WAITALL) != 4) return false;
    len = ntohl(len);
    out.resize(len);
    size_t off = 0;
    while (off < len) {
        ssize_t n = recv(fd, out.data() + off, len - off, 0);
        if (n <= 0) return false;
        off += n;
    }
    return true;
}
static int connect_to(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) < 0) {
        close(fd); return -1;
    }
    return fd;
}

class IntegrationTest : public ::testing::Test {
protected:
    static constexpr int PORT = 19000;
    std::string dbpath;
    std::unique_ptr<Database> db;
    std::unique_ptr<Logic> logic;
    int srv = -1;
    std::thread accept_th;
    std::atomic<bool> stop{false};
    std::vector<std::thread> workers;

    static void client_loop(int fd, Database& db, Logic& logic) {
        std::optional<User> user;
        std::string raw;
        while (recv_message(fd, raw)) {
            Message m = Message::parse(raw);
            std::string resp;
            if (m.cmd == "LOGIN") {
                auto rows = db.query(
                    "SELECT id, role FROM users WHERE login=? AND password=?",
                    { m.p.count("login") ? m.p["login"] : "",
                      m.p.count("password") ? m.p["password"] : "" });
                if (!rows.empty()) {
                    user = User{ std::stoi(rows[0]["id"]), rows[0]["role"] };
                    resp = "status=OK;role=" + user->role;
                } else {
                    resp = "status=ERROR;code=AUTH_REQUIRED;message=bad";
                }
            } else {
                resp = logic.handle(m, user);
            }
            if (!send_message(fd, resp)) break;
        }
        close(fd);
    }

    void SetUp() override {
        dbpath = "/tmp/cinema_int_" + std::to_string(::getpid()) + "_" +
                 std::to_string(reinterpret_cast<uintptr_t>(this)) + ".db";
        std::remove(dbpath.c_str());
        db = std::make_unique<Database>(dbpath);
        db->init();
        logic = std::make_unique<Logic>(*db);

        srv = socket(AF_INET, SOCK_STREAM, 0);
        int opt = 1;
        setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(PORT);
        ASSERT_GE(bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)), 0);
        ASSERT_GE(listen(srv, 50), 0);

        accept_th = std::thread([this]() {
            while (!stop) {
                sockaddr_in cli{};
                socklen_t len = sizeof(cli);
                int cfd = accept(srv, reinterpret_cast<sockaddr*>(&cli), &len);
                if (cfd < 0) break;
                workers.emplace_back(client_loop, cfd,
                                     std::ref(*db), std::ref(*logic));
            }
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    void TearDown() override {
        stop = true;
        shutdown(srv, SHUT_RDWR);
        close(srv);
        if (accept_th.joinable()) accept_th.join();
        for (auto& w : workers) if (w.joinable()) w.join();
        logic.reset();
        db.reset();
        std::remove(dbpath.c_str());
    }
};

TEST_F(IntegrationTest, FullUserScenario) {
    int fd = connect_to(PORT);
    ASSERT_GE(fd, 0);
    std::string r;

    ASSERT_TRUE(send_message(fd, "cmd=LOGIN;login=user;password=user"));
    ASSERT_TRUE(recv_message(fd, r));
    EXPECT_NE(r.find("status=OK"), std::string::npos);

    ASSERT_TRUE(send_message(fd, "cmd=LIST_FILMS"));
    ASSERT_TRUE(recv_message(fd, r));
    EXPECT_NE(r.find("Матрица"), std::string::npos);

    ASSERT_TRUE(send_message(fd, "cmd=BOOK;session_id=1;row=2;seat=2"));
    ASSERT_TRUE(recv_message(fd, r));
    EXPECT_NE(r.find("booking_id="), std::string::npos);

    close(fd);
}

TEST_F(IntegrationTest, LoginFailure) {
    int fd = connect_to(PORT);
    ASSERT_GE(fd, 0);
    std::string r;
    ASSERT_TRUE(send_message(fd, "cmd=LOGIN;login=user;password=WRONG"));
    ASSERT_TRUE(recv_message(fd, r));
    EXPECT_NE(r.find("AUTH_REQUIRED"), std::string::npos);
    close(fd);
}

TEST_F(IntegrationTest, AuthStatePerConnection) {
    int a = connect_to(PORT), b = connect_to(PORT);
    ASSERT_GE(a, 0); ASSERT_GE(b, 0);
    std::string r;

    ASSERT_TRUE(send_message(a, "cmd=LOGIN;login=user;password=user"));
    ASSERT_TRUE(recv_message(a, r));

    ASSERT_TRUE(send_message(b, "cmd=BOOK;session_id=1;row=3;seat=3"));
    ASSERT_TRUE(recv_message(b, r));
    EXPECT_NE(r.find("AUTH_REQUIRED"), std::string::npos);

    close(a); close(b);
}

TEST_F(IntegrationTest, ConcurrentBookingsRaceForSameSeat) {
    const int N = 8;
    std::vector<int> fds(N);
    for (int i = 0; i < N; ++i) {
        fds[i] = connect_to(PORT);
        ASSERT_GE(fds[i], 0);
        std::string r;
        ASSERT_TRUE(send_message(fds[i], "cmd=LOGIN;login=user;password=user"));
        ASSERT_TRUE(recv_message(fds[i], r));
    }

    std::atomic<int> ok_count{0}, taken_count{0};
    std::vector<std::thread> ts;
    for (int i = 0; i < N; ++i) {
        ts.emplace_back([&, i]() {
            std::string r;
            send_message(fds[i], "cmd=BOOK;session_id=1;row=1;seat=1");
            if (recv_message(fds[i], r)) {
                if (r.find("status=OK") != std::string::npos) ok_count++;
                else if (r.find("SEAT_TAKEN") != std::string::npos) taken_count++;
            }
        });
    }
    for (auto& t : ts) t.join();

    EXPECT_EQ(ok_count.load(), 1);
    EXPECT_EQ(taken_count.load(), N - 1);

    for (int fd : fds) close(fd);
}

TEST_F(IntegrationTest, AdminFlow) {
    int fd = connect_to(PORT);
    ASSERT_GE(fd, 0);
    std::string r;

    ASSERT_TRUE(send_message(fd, "cmd=LOGIN;login=admin;password=admin"));
    ASSERT_TRUE(recv_message(fd, r));
    EXPECT_NE(r.find("role=admin"), std::string::npos);

    ASSERT_TRUE(send_message(fd, "cmd=STATS"));
    ASSERT_TRUE(recv_message(fd, r));
    EXPECT_NE(r.find("active="), std::string::npos);

    close(fd);
}

TEST_F(IntegrationTest, MalformedMessagesDontCrashServer) {
    int fd = connect_to(PORT);
    ASSERT_GE(fd, 0);
    std::string r;

    ASSERT_TRUE(send_message(fd, "garbage_without_cmd"));
    ASSERT_TRUE(recv_message(fd, r));
    EXPECT_NE(r.find("BAD_REQUEST"), std::string::npos);

    ASSERT_TRUE(send_message(fd, "cmd="));
    ASSERT_TRUE(recv_message(fd, r));
    EXPECT_NE(r.find("BAD_REQUEST"), std::string::npos);

    ASSERT_TRUE(send_message(fd, "cmd=LIST_FILMS"));
    ASSERT_TRUE(recv_message(fd, r));
    EXPECT_NE(r.find("status=OK"), std::string::npos);

    close(fd);
}

TEST_F(IntegrationTest, ManySequentialClients) {
    for (int i = 0; i < 20; ++i) {
        int fd = connect_to(PORT);
        ASSERT_GE(fd, 0);
        std::string r;
        ASSERT_TRUE(send_message(fd, "cmd=LIST_FILMS"));
        ASSERT_TRUE(recv_message(fd, r));
        EXPECT_NE(r.find("status=OK"), std::string::npos);
        close(fd);
    }
}
