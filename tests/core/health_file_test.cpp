// Файл здоровья profileN_health.csv (D-88): запись и чтение сессий с
// пробами и опросом, испорченные строки, чужой файл.

#include "core/health_file.h"

#include <gtest/gtest.h>

#include <string>

namespace aim::core {
namespace {

HealthSession sample() {
    HealthSession s;
    s.when = {.year = 2026, .month = 10, .day = 22, .hour = 20, .minute = 5, .second = 7};
    s.protocol = HealthProtocol::Long;
    s.series = 2;
    s.hardware = "Windows; DELL U2720Q, 144 Гц\nсырой ввод";
    s.complete = true;
    s.slow_frames_pct = 0.25;
    s.raw_input = true;
    s.resized = true;
    s.probes.push_back({.kind = ProbeKind::Response,
                        .signal = 1'523'400'123,
                        .click = 1'801'200'456,
                        .reaction_ms = 277.800333,
                        .net_ms = 262.1,
                        .display_ms = 12.5,
                        .input_ms = 1.0,
                        .correction_ms = 2.2,
                        .button = MouseButton::Right,
                        .raw = true});
    s.probes.push_back({.kind = ProbeKind::FalseStart, .click = 2'000'000'000});
    s.probes.push_back({.kind = ProbeKind::Timeout,
                        .signal = 3'000'000'000,
                        .click = 33'000'000'000,
                        .reaction_ms = 30'000,
                        .net_ms = 30'000});
    return s;
}

std::string file_of(const std::vector<HealthSession>& sessions) {
    std::string text = health_file_header("\n");
    for (const HealthSession& s : sessions)
        text += health_session_text(s, "\n");
    return text;
}

TEST(HealthFile, NameAndHeader) {
    EXPECT_EQ(health_file_name(3), "profile3_health.csv");
    EXPECT_EQ(health_file_header("\r\n"), std::string(kHealthVersionLine) + "\r\n" +
                                              std::string(kHealthSessionHeader) + "\r\n" +
                                              std::string(kHealthProbeHeader) + "\r\n");
}

TEST(HealthFile, SessionLines) {
    const std::string text = health_session_text(sample(), "\n");
    EXPECT_TRUE(
        text.starts_with("s,2026-10-22,20:05:07,10min,2,1,0.25,1,0,1,0,,,,,,"
                         "Windows; DELL U2720Q  144 Гц сырой ввод\n"))
        << text;
    EXPECT_NE(text.find("\np,response,1523400123,1801200456,277.800333,262.1,12.5,1,2.2,right,1\n"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("\np,early,0,2000000000,0,0,0,0,0,left,0\n"), std::string::npos);
    EXPECT_NE(text.find("\np,timeout,3000000000,33000000000,30000,30000,0,0,0,left,0\n"),
              std::string::npos);
}

TEST(HealthFile, RoundTripWithAndWithoutSurvey) {
    HealthSession a = sample();
    a.hardware = clean_health_key(a.hardware);
    HealthSession b = sample();
    b.hardware = "";
    b.protocol = HealthProtocol::Short;
    HealthSurvey q;
    q.sleep_hours = 6.5;
    q.caffeine = true;
    q.unwell = true;
    b.survey = q;  // сонливость пропущена
    HealthSession c = b;
    HealthSurvey full;
    full.sleep_hours = 4.0;
    full.sleepiness = 9;
    full.alcohol = true;
    c.survey = full;
    c.probes.clear();
    const HealthFile f = read_health(file_of({a, b, c}));
    EXPECT_TRUE(f.known);
    EXPECT_EQ(f.skipped, 0);
    ASSERT_EQ(f.sessions.size(), 3U);
    EXPECT_EQ(f.sessions[0], a);
    EXPECT_EQ(f.sessions[1], b);
    EXPECT_EQ(f.sessions[2], c);
}

TEST(HealthFile, BrokenLinesDropTheirWholeSession) {
    const HealthSession s = sample();
    std::string text = health_file_header("\n");
    text += "p,response,1,2,250,250,0,0,0,left,1\n";  // проба без сессии
    text += health_session_text(s, "\n");
    // Испорченная проба: вся сессия — мимо, следующая — читается.
    std::string bad = health_session_text(s, "\n");
    bad.replace(bad.find("right"), 5, "thumb");
    text += bad;
    text += "s,2026-13-01,20:00:00,3min,1,1,0,1,0,0,0,,,,,,\n";  // нет 13-го месяца
    text += "p,response,1,2,250,250,0,0,0,left,1\n";
    text += "s,2026-10-22,20:00:00,3min,1,1,0,1,0,0,1,25,,0,0,0,\n";  // сон 25 ч
    text += "s,2026-10-22,20:00:00,3min,0,1,0,1,0,0,0,,,,,,\n";        // серия 0
    text += "s,2026-10-22,20:00:00,3min,1,1,0,1,0,0,0,7,,0,0,0,\n";  // ответы без опроса
    text += "x,что-то\n";
    text += health_session_text(s, "\r\n");
    const HealthFile f = read_health(text);
    EXPECT_EQ(f.skipped, 6);
    ASSERT_EQ(f.sessions.size(), 2U);
    EXPECT_EQ(f.sessions[1].probes.size(), s.probes.size());
}

TEST(HealthFile, ForeignFileIsNotOurs) {
    EXPECT_FALSE(read_health("").known);
    EXPECT_FALSE(read_health("date,time\n2026-10-22,20:00:00\n").known);
    EXPECT_TRUE(read_health(std::string("\xEF\xBB\xBF") + health_file_header("\n")).known)
        << "метка BOM в начале — тот же файл";
}

TEST(HealthFile, Words) {
    for (const HealthProtocol p : {HealthProtocol::Short, HealthProtocol::Long})
        EXPECT_EQ(parse_protocol(protocol_word(p)), p);
    for (const ProbeKind k : {ProbeKind::Response, ProbeKind::FalseStart, ProbeKind::Timeout})
        EXPECT_EQ(parse_probe(probe_word(k)), k);
    EXPECT_FALSE(parse_protocol("5min"));
    EXPECT_FALSE(parse_probe(""));
    EXPECT_EQ(clean_health_key("  a,b\r\nc  "), "a b  c");
}

}  // namespace
}  // namespace aim::core
