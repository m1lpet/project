#include <gtest/gtest.h>
#include "logic.h"

TEST(MessageTest, ParseSimple) {
    auto m = Message::parse("cmd=LIST_FILMS");
    EXPECT_EQ(m.cmd, "LIST_FILMS");
    EXPECT_TRUE(m.p.empty());
}

TEST(MessageTest, ParseWithParams) {
    auto m = Message::parse("cmd=BOOK;session_id=1;row=2;seat=3");
    EXPECT_EQ(m.cmd, "BOOK");
    EXPECT_EQ(m.p.at("session_id"), "1");
    EXPECT_EQ(m.p.at("row"), "2");
    EXPECT_EQ(m.p.at("seat"), "3");
}

TEST(MessageTest, ParseIgnoresGarbageWithoutEq) {
    auto m = Message::parse("cmd=BOOK;garbage;row=2");
    EXPECT_EQ(m.cmd, "BOOK");
    EXPECT_EQ(m.p.size(), 1u);
    EXPECT_EQ(m.p.at("row"), "2");
}

TEST(MessageTest, ParseEmptyValue) {
    auto m = Message::parse("cmd=REGISTER;login=;password=x");
    EXPECT_EQ(m.p.at("login"), "");
    EXPECT_EQ(m.p.at("password"), "x");
}

TEST(MessageTest, SerializeRoundTrip) {
    Message m;
    m.cmd = "BOOK";
    m.p["session_id"] = "1";
    m.p["row"] = "2";
    m.p["seat"] = "3";
    auto s = m.serialize();
    auto back = Message::parse(s);
    EXPECT_EQ(back.cmd, "BOOK");
    EXPECT_EQ(back.p, m.p);
}

TEST(MessageTest, SerializeEmptyParams) {
    Message m;
    m.cmd = "STATS";
    EXPECT_EQ(m.serialize(), "cmd=STATS");
}
