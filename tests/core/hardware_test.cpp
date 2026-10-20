// Наборы оборудования игрока (D-89): поправка сверх автоматического вычета,
// имя для файлов, шаг и границы поправок.

#include "core/hardware.h"

#include <gtest/gtest.h>

#include <limits>
#include <string>

namespace aim::core {
namespace {

TEST(Hardware, CorrectionIsMouseAndMonitorOnScreenOnlyMouseForSound) {
    const HardwareSet set{.name = "Монитор + мышь", .monitor_ms = 6.5, .mouse_ms = 2.0, .date = {}};
    EXPECT_EQ(correction(set, Stimulus::Screen), ms(8) + ms(1) / 2);
    EXPECT_EQ(correction(set, Stimulus::Target), ms(8) + ms(1) / 2);
    EXPECT_EQ(correction(set, Stimulus::Peek), ms(8) + ms(1) / 2);
    EXPECT_EQ(correction(set, Stimulus::Sound), ms(2)) << "у звука монитор не участвует (D-85)";
    EXPECT_EQ(correction(HardwareSet{}, Stimulus::Screen), 0U);
}

TEST(Hardware, NameForFilesHasNoCommasOrControlChars) {
    EXPECT_EQ(clean_hardware_name("  LG 27GN800, G Pro\t "), "LG 27GN800  G Pro");
    EXPECT_EQ(clean_hardware_name(" , "), "");
    EXPECT_EQ(clean_hardware_name(std::string(60, 'x')), std::string(kMaxScenarioName, 'x'));
}

TEST(Hardware, CorrectionIsClampedToStepAndBounds) {
    EXPECT_DOUBLE_EQ(clamp_correction(3.26, kMaxMonitorMs), 3.5);
    EXPECT_DOUBLE_EQ(clamp_correction(-2.0, kMaxMonitorMs), 0.0);
    EXPECT_DOUBLE_EQ(clamp_correction(500.0, kMaxMouseMs), kMaxMouseMs);
    EXPECT_DOUBLE_EQ(clamp_correction(std::numeric_limits<double>::quiet_NaN(), kMaxMouseMs), 0.0);
    EXPECT_EQ(parse_method(method_word(HardwareMethod::Numbers)), HardwareMethod::Numbers);
    EXPECT_EQ(parse_method(method_word(HardwareMethod::Camera)), HardwareMethod::Camera);
    EXPECT_EQ(parse_method("sensor"), HardwareMethod::Sensor) << "вторая мышь (D-89)";
    EXPECT_FALSE(parse_method("arduino")) << "фотодатчика ещё нет";
}

}  // namespace
}  // namespace aim::core
