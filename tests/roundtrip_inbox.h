#pragma once

#include <string>
#include <unistd.h>

// Use a private directory, never the installed game's files. Exercise both
// actual command readers, including truncation, ticket and delayed readback.
template<class Frame>
void CheckInbox(const char* inbox, const char* result, Frame frame,
                std::string& calls, const std::string& expected) {
    char dir[] = "/data/local/tmp/ct-inbox-XXXXXX";
    if (!mkdtemp(dir) || chdir(dir)) {
        CHECK(false, "create isolated test directory");
        return;
    }
    auto send = [&](const std::string& line) {
        FILE* f = std::fopen(inbox, "w");
        if (!f) return false;
        std::fprintf(f, "%s\n", line.c_str());
        return std::fclose(f) == 0;
    };
    auto read = [&]() {
        char buf[1024]{};
        FILE* f = std::fopen(result, "r");
        if (f) { std::fread(buf, 1, sizeof(buf)-1, f); std::fclose(f); }
        return std::string(buf);
    };
    auto step = [&](double now, bool idle = true) { comfort::testFrameTime = now; frame(now, idle); };
    calls.clear();
    CHECK(send("status"), "create status");
    step(10, false);
    CHECK(read().find(" rt=0\n") != std::string::npos, "active input blocks ticket");
    send("status");
    step(11);
    CHECK(read().find(" rt=11000000\n") != std::string::npos, "issue fresh ticket");
    send("roundtrip-11000000");
    step(11.30);
    step(11.32);
    CHECK(calls.empty(), "no movement until release");
    step(11.47);
    CHECK(calls == expected && read().find("outbound sent") != std::string::npos, "outbound without rumble");
    step(11.70);
    CHECK(calls == expected + expected && read().find("PASS") == std::string::npos, "wait for actual return");
    step(11.95);
    CHECK(read().find("id=11000000") != std::string::npos && read().find("=> PASS") != std::string::npos,
          "measured return and matching ticket");
    send("roundtrip-11000000");
    step(12.10);
    CHECK(read().find("[ABORTED]") == 0 && calls == expected + expected, "no repeated move on replay");
    send("status");
    step(13);
    send("roundtrip-13000000");
    step(13.30);
    step(13.33);
    step(13.48, false);
    CHECK(read().find("[ABORTED]") == 0 && calls == expected + expected, "user input cancels before release");
    struct stat st{};
    CHECK(stat(inbox, &st) == 0 && st.st_size == 0, "command consumed");
    CHECK(!unlink(inbox) && !unlink(result) && !chdir("/") && !rmdir(dir), "no test files left");
}
