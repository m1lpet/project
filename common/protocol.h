#pragma once
#include <string>
#include <cstdint>
#include <stdexcept>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>

// Формат: 4 байта (big-endian) длина + JSON-строка.
// Для простоты "JSON" здесь — плоский текст вида "cmd=BOOK;session_id=1;seat_id=2".
// В реальном проекте подключите nlohmann/json.

inline bool send_all(int fd, const char* buf, size_t n) {
    size_t sent = 0;
    while (sent < n) {
        ssize_t r = ::send(fd, buf + sent, n - sent, 0);
        if (r <= 0) return false;
        sent += static_cast<size_t>(r);
    }
    return true;
}

inline bool recv_all(int fd, char* buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = ::recv(fd, buf + got, n - got, 0);
        if (r <= 0) return false;
        got += static_cast<size_t>(r);
    }
    return true;
}

inline bool send_message(int fd, const std::string& msg) {
    uint32_t len = htonl(static_cast<uint32_t>(msg.size()));
    if (!send_all(fd, reinterpret_cast<char*>(&len), sizeof(len))) return false;
    return send_all(fd, msg.data(), msg.size());
}

inline bool recv_message(int fd, std::string& out) {
    uint32_t len_be = 0;
    if (!recv_all(fd, reinterpret_cast<char*>(&len_be), sizeof(len_be))) return false;
    uint32_t len = ntohl(len_be);
    if (len > 1024 * 1024) return false; // защита от мусора
    out.resize(len);
    return recv_all(fd, out.data(), len);
}