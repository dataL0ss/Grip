#include "common/analog_math.hpp"
#include "common/keycodes.hpp"
#include "common/profile.hpp"
#include "common/remapper.hpp"
#include "common/report_decoder.hpp"
#include "common/rumble_mixer.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>

using namespace grip;

namespace {

std::array<uint8_t, 16> make_report06(int16_t lx, int16_t ly, int16_t rx, int16_t ry,
                                      uint16_t lt, uint16_t rt, uint8_t hat,
                                      uint32_t buttons19, uint16_t vendor13) {
    std::array<uint8_t, 16> pkt{};
    pkt[0] = kGamepadReportId;
    uint8_t* p = pkt.data() + 1;
    auto put_s16 = [&](size_t off, int16_t v) {
        uint16_t u = static_cast<uint16_t>(v);
        p[off] = static_cast<uint8_t>(u & 0xFF);
        p[off + 1] = static_cast<uint8_t>((u >> 8) & 0xFF);
    };
    put_s16(0, lx);
    put_s16(2, ly);
    put_s16(4, rx);
    put_s16(6, ry);

    auto put_bits = [&](size_t start, size_t count, uint32_t val) {
        for (size_t i = 0; i < count; ++i) {
            if ((val >> i) & 1u) {
                size_t idx = start + i;
                p[idx / 8] |= static_cast<uint8_t>(1u << (idx % 8));
            }
        }
    };
    put_bits(64, 10, lt & 0x3FF);
    put_bits(74, 10, rt & 0x3FF);
    put_bits(84, 4, hat & 0x0F);
    put_bits(88, 19, buttons19);
    put_bits(107, 13, vendor13);
    return pkt;
}

}  // namespace

TEST(ReportDecoder, DecodesReport06SticksTriggersHatButtonsAndPaddles) {
    // A (bit 0), RB (bit 5), G1 (bit 11), P1 (vendor bit 0), S2 (vendor bit 5), hat=1 (UP+RIGHT)
    uint32_t btns = (1u << 0) | (1u << 5) | (1u << 11);
    uint16_t vendor = (1u << 0) | (1u << 5);
    auto pkt = make_report06(-12345, 23456, 30000, -30000, 512, 1023, 1, btns, vendor);

    auto st = decode_gamepad_report(pkt.data(), pkt.size());
    ASSERT_TRUE(st.has_value());
    EXPECT_EQ(st->lx, -12345);
    EXPECT_EQ(st->ly, 23456);
    EXPECT_EQ(st->rx, 30000);
    EXPECT_EQ(st->ry, -30000);
    EXPECT_EQ(st->lt, 512);
    EXPECT_EQ(st->rt, 1023);
    EXPECT_TRUE(st->pressed(Button::A));
    EXPECT_TRUE(st->pressed(Button::RB));
    EXPECT_TRUE(st->pressed(Button::G1));
    EXPECT_TRUE(st->pressed(Button::P1));
    EXPECT_TRUE(st->pressed(Button::S2));
    EXPECT_TRUE(st->pressed(Button::DpadUp));
    EXPECT_TRUE(st->pressed(Button::DpadRight));
    EXPECT_FALSE(st->pressed(Button::B));
}

TEST(ReportDecoder, RejectsInvalidOrTruncatedReports) {
    std::array<uint8_t, 16> bad{};
    bad[0] = 0x58;
    EXPECT_FALSE(decode_gamepad_report(bad.data(), bad.size()).has_value());
    bad[0] = kGamepadReportId;
    EXPECT_FALSE(decode_gamepad_report(bad.data(), 10).has_value());
}

TEST(ReportDecoder, DecodesBragiSoftwareModeExtraKeyMask) {
    std::array<uint8_t, 64> pkt{};
    pkt[0] = kBragiEventReportId;
    pkt[2] = kBragiKeyEventType;
    // P2 (bit 19), S1 (bit 22), G4 (bit 29), Profile (bit 31)
    uint32_t mask = (1u << 19) | (1u << 22) | (1u << 29) | (1u << 31);
    pkt[3] = static_cast<uint8_t>(mask & 0xFF);
    pkt[4] = static_cast<uint8_t>((mask >> 8) & 0xFF);
    pkt[5] = static_cast<uint8_t>((mask >> 16) & 0xFF);
    pkt[6] = static_cast<uint8_t>((mask >> 24) & 0xFF);

    auto decoded = decode_bragi_key_event(pkt.data(), pkt.size());
    ASSERT_TRUE(decoded.has_value());
    EXPECT_NE(*decoded & button_bit(Button::P2), 0u);
    EXPECT_NE(*decoded & button_bit(Button::S1), 0u);
    EXPECT_NE(*decoded & button_bit(Button::G4), 0u);
    EXPECT_NE(*decoded & button_bit(Button::Profile), 0u);
    EXPECT_EQ(*decoded & button_bit(Button::P1), 0u);
}

TEST(ReportDecoder, HardwareDecopierSuppressesOnboardPaddleCopies) {
    HardwareDecopier dec;
    // Frame 1: P1 pressed simultaneously with onboard copy A
    RawControllerState f1{};
    f1.set(Button::P1);
    f1.set(Button::A);
    auto out1 = dec.apply(f1);
    EXPECT_TRUE(out1.pressed(Button::P1));
    EXPECT_FALSE(out1.pressed(Button::A));

    // Frame 2: P1 released, real A pressed directly
    RawControllerState f2{};
    f2.set(Button::A);
    auto out2 = dec.apply(f2);
    EXPECT_FALSE(out2.pressed(Button::P1));
    EXPECT_TRUE(out2.pressed(Button::A));
}

TEST(AnalogMath, DeadzoneCurveAndSniperScaling) {
    StickCalibration cal{};
    StickTuning tuning;
    tuning.inner_deadzone = 0.10f;
    tuning.outer_deadzone = 0.05f;
    tuning.curve = curve_for_preset("linear");

    // Inside deadzone -> 0
    auto [z_x, z_y] = process_stick(2000, -1500, true, cal, tuning, 1.0f);
    EXPECT_EQ(z_x, 0);
    EXPECT_EQ(z_y, 0);

    // Full deflection -> full int16, halved under 0.5 sniper scale
    auto [full_x, full_y] = process_stick(32767, 0, true, cal, tuning, 1.0f);
    EXPECT_EQ(full_x, 32767);
    EXPECT_EQ(full_y, 0);

    auto [snip_x, snip_y] = process_stick(32767, 0, true, cal, tuning, 0.40f);
    EXPECT_NEAR(snip_x, 13107, 5);
    EXPECT_EQ(snip_y, 0);
}

TEST(AnalogMath, HairTriggerSnapsTo255) {
    TriggerTuning tt;
    tt.inner_deadzone = 0.02f;
    tt.hair_trigger = true;
    tt.hair_threshold = 0.10f;
    EXPECT_EQ(process_trigger(50, tt), 0);
    EXPECT_EQ(process_trigger(120, tt), 255);
}

TEST(AnalogMath, HallEffectCalibrationRecentersAndNormalizesRimAndTriggers) {
    StickCalibration cal{};
    cal.lx_center = 1200;
    cal.ly_center = -900;
    cal.lx_scale_neg = 32768.0f / (1200.0f - (-28000.0f));
    cal.lx_scale_pos = 32767.0f / (29000.0f - 1200.0f);
    cal.lt_min = 40;
    cal.lt_max = 900;

    StickTuning tuning;
    tuning.inner_deadzone = 0.0f;
    tuning.outer_deadzone = 0.0f;
    tuning.curve = curve_for_preset("linear");

    // Drifted raw center (1200, -900) maps cleanly to (0, 0)
    auto [cx, cy] = process_stick(1200, -900, false, cal, tuning, 1.0f);
    EXPECT_EQ(cx, 0);
    EXPECT_EQ(cy, 0);

    // Measured physical rim (-28000 / +29000) maps to full int16 range
    auto [neg_x, _1] = process_stick(-28000, -900, false, cal, tuning, 1.0f);
    auto [pos_x, _2] = process_stick(29000, -900, false, cal, tuning, 1.0f);
    EXPECT_NEAR(neg_x, -32768, 4);
    EXPECT_NEAR(pos_x, 32767, 4);

    // Calibrated trigger range (40..900) maps cleanly to 0..255
    TriggerTuning tt;
    tt.inner_deadzone = 0.0f;
    tt.outer_deadzone = 0.0f;
    EXPECT_EQ(process_trigger(40, tt, cal.lt_min, cal.lt_max), 0);
    EXPECT_EQ(process_trigger(900, tt, cal.lt_min, cal.lt_max), 255);
}

TEST(Remapper, ShiftLayerSniperAndDaemonActions) {
    RemapEngine engine;
    Profile p = make_default_profile();
    engine.set_profile(p);

    // Base P1 -> A
    RawControllerState s1{};
    s1.set(Button::P1);
    auto o1 = engine.process(s1);
    EXPECT_NE(o1.gamepad.xbox_buttons & (1u << 0), 0u);  // A

    // Hold S2 (Shift) + P1 -> LS (bit 9) and G1 -> KEY_F12
    RawControllerState s2{};
    s2.set(Button::S2);
    s2.set(Button::P1);
    s2.set(Button::G1);
    auto o2 = engine.process(s2);
    EXPECT_TRUE(o2.shift_active);
    EXPECT_EQ(o2.gamepad.xbox_buttons & (1u << 0), 0u);
    EXPECT_NE(o2.gamepad.xbox_buttons & (1u << 9), 0u);  // LS
    EXPECT_TRUE(o2.held_keys.count(key_code_from_name("KEY_F12")) == 1);

    // Edge-triggered G4 -> MicMute only fires once while held
    RawControllerState s3{};
    s3.set(Button::G4);
    auto o3 = engine.process(s3);
    ASSERT_EQ(o3.actions.size(), 1u);
    EXPECT_EQ(o3.actions[0], DaemonAction::MicMute);
    auto o4 = engine.process(s3);
    EXPECT_TRUE(o4.actions.empty());
}

TEST(RumbleMixer, BuildsReport09AndMixesEffectsWithExpiry) {
    auto pkt = build_rumble_packet(0x80, 0x40);
    EXPECT_EQ(pkt[0], 0x09);
    EXPECT_EQ(pkt[2], 0x6a);
    EXPECT_EQ(pkt[8], 0x80);
    EXPECT_EQ(pkt[9], 0x40);
    EXPECT_EQ(pkt[12], 0xeb);

    RumbleMixer mixer;
    mixer.set_gains(1.0f, 1.0f, 1.0f, 50);
    mixer.upload(1, RumbleEffect{65535, 32768, 20});  // Stretched to 50ms
    auto t0 = RumbleMixer::Clock::now();
    mixer.play(1, 1, t0);
    auto [h1, l1] = mixer.sample(t0 + std::chrono::milliseconds(30));
    EXPECT_EQ(h1, 255);
    EXPECT_NEAR(l1, 128, 2);

    auto [h2, l2] = mixer.sample(t0 + std::chrono::milliseconds(60));
    EXPECT_EQ(h2, 0);
    EXPECT_EQ(l2, 0);
}

TEST(ProfileJson, RoundTripPreservesAllSettings) {
    Profile p = make_default_profile();
    p.name = "Apex Legends";
    p.match_classes = {"steam_app_1172470"};
    p.rgb_color = "#ff55aa";
    p.rgb_brightness = 65;
    p.sidetone_level = 7;
    p.right_stick.preset = "dynamic";
    p.right_stick.curve = curve_for_preset("dynamic");

    auto text = profile_to_json(p);
    auto back = profile_from_json(text);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->name, p.name);
    EXPECT_EQ(back->match_classes, p.match_classes);
    EXPECT_EQ(back->rgb_color, "#ff55aa");
    EXPECT_EQ(back->rgb_brightness, 65);
    EXPECT_EQ(back->sidetone_level, 7);
    EXPECT_EQ(back->right_stick.preset, "dynamic");
    EXPECT_FLOAT_EQ(back->right_stick.curve[1].y, p.right_stick.curve[1].y);
}

TEST(RumbleMixer, HugeRepeatCountDoesNotOverflowClock) {
    RumbleMixer mixer;
    mixer.set_gains(1.0f, 1.0f, 1.0f, 25);
    mixer.upload(1, RumbleEffect{65535, 32768, 5000});
    auto t0 = RumbleMixer::Clock::now();
    mixer.play(1, std::numeric_limits<int>::max(), t0);
    auto [h, l] = mixer.sample(t0 + std::chrono::milliseconds(100));
    EXPECT_EQ(h, 255);
    EXPECT_NEAR(l, 128, 2);
}

TEST(Remapper, MacroSafetyProfileSwitchIncompleteAndZeroDelay) {
    RemapEngine engine;
    Profile p = make_default_profile();
    // Incomplete press-only macro (no release step) should auto-release after final delay
    p.bindings["G1"] = {BindingKind::Macro, "", {{"KEY_A", true, 30}}};
    // Zero-delay press+release should not collapse inside a single frame
    p.bindings["G2"] = {BindingKind::Macro, "", {{"KEY_B", true, 0}, {"KEY_B", false, 0}}};
    engine.set_profile(p);

    const int key_a = key_code_from_name("KEY_A");
    const int key_b = key_code_from_name("KEY_B");
    auto t0 = RemapEngine::Clock::now();
    RawControllerState s1{};
    s1.set(Button::G1);
    auto o1 = engine.process(s1, t0);
    EXPECT_EQ(o1.held_keys.count(key_a), 1u);

    // Switching profile immediately clears in-flight macro holds
    engine.set_profile(p);
    auto o_sw = engine.tick_macros(t0 + std::chrono::milliseconds(5));
    EXPECT_EQ(o_sw.held_keys.count(key_a), 0u);

    // Re-trigger G1 and let it expire cleanly past 30ms
    RawControllerState empty{};
    engine.process(empty, t0 + std::chrono::milliseconds(10));
    auto o_run = engine.process(s1, t0 + std::chrono::milliseconds(15));
    EXPECT_EQ(o_run.held_keys.count(key_a), 1u);
    auto o_done = engine.process(empty, t0 + std::chrono::milliseconds(60));
    EXPECT_EQ(o_done.held_keys.count(key_a), 0u);

    // Zero-delay press+release on G2 holds KEY_B on trigger frame, releases 1ms later
    RawControllerState s2{};
    s2.set(Button::G2);
    auto o_z1 = engine.process(s2, t0 + std::chrono::milliseconds(100));
    EXPECT_EQ(o_z1.held_keys.count(key_b), 1u);
    auto o_z2 = engine.process(empty, t0 + std::chrono::milliseconds(102));
    EXPECT_EQ(o_z2.held_keys.count(key_b), 0u);
}

TEST(ProfileJson, FilenameCollisionProtectionStrictSortAndHexValidation) {
    auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto tmp = std::filesystem::temp_directory_path() /
               ("grip_test_prof_" + std::to_string(stamp));
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);

    Profile def = make_default_profile();
    ASSERT_TRUE(save_profile_file(def, tmp));

    // "Default!" must NOT overwrite or delete Default.json
    Profile bang = make_default_profile();
    bang.name = "Default!";
    bang.rgb_brightness = 33;
    ASSERT_TRUE(save_profile_file(bang, tmp));
    EXPECT_TRUE(delete_profile_file("Default!", tmp));
    EXPECT_FALSE(delete_profile_file("Default", tmp));

    // Duplicate Default JSON files must not violate std::sort strict weak ordering
    {
        std::ofstream dup(tmp / "Default_copy.json");
        dup << profile_to_json(def) << "\n";
    }
    auto loaded = load_all_profiles(tmp);
    EXPECT_GE(loaded.size(), 2u);
    EXPECT_EQ(loaded.front().name, "Default");

    // Distinct names with same sanitized stem must coexist
    Profile a = make_default_profile();
    a.name = "FPS 1";
    Profile b = make_default_profile();
    b.name = "FPS_1";
    ASSERT_TRUE(save_profile_file(a, tmp));
    ASSERT_TRUE(save_profile_file(b, tmp));
    auto loaded2 = load_all_profiles(tmp);
    bool has_space = false, has_under = false;
    for (const auto& pr : loaded2) {
        if (pr.name == "FPS 1") has_space = true;
        if (pr.name == "FPS_1") has_under = true;
    }
    EXPECT_TRUE(has_space);
    EXPECT_TRUE(has_under);

    // Strict hex color parsing
    uint8_t r = 0, g = 0, bl = 0;
    EXPECT_TRUE(parse_hex_color("#1a2b3c", r, g, bl));
    EXPECT_EQ(r, 0x1a);
    EXPECT_EQ(g, 0x2b);
    EXPECT_EQ(bl, 0x3c);
    EXPECT_FALSE(parse_hex_color("#12zzzz", r, g, bl));
    EXPECT_FALSE(parse_hex_color("+12345", r, g, bl));
    EXPECT_FALSE(parse_hex_color(" 12345", r, g, bl));

    std::filesystem::remove_all(tmp, ec);
}

TEST(Keycodes, CrossPlatformEvdevAndWin32Mapping) {
    EXPECT_EQ(key_code_from_name("KEY_SPACE"), 57);
    EXPECT_EQ(key_code_from_name("space"), 57);
    EXPECT_EQ(key_code_from_name("KEY_F12"), 88);
    EXPECT_EQ(key_code_from_name("KEY_LEFTCTRL"), 29);
    EXPECT_EQ(key_code_from_name("KEY_NOT_A_KEY"), -1);

    WinKeyMapping m{};
    ASSERT_TRUE(win32_key_from_code(key_code_from_name("KEY_UP"), m));
    EXPECT_EQ(m.scancode, 0x48);
    EXPECT_TRUE(m.extended);

    ASSERT_TRUE(win32_key_from_code(key_code_from_name("KEY_MUTE"), m));
    EXPECT_EQ(m.vk, 0xAD);
}

TEST(AnalogMath, XInputThumbYFlipsHidDown) {
    EXPECT_EQ(xinput_thumb_y_from_hid(0), 0);
    EXPECT_EQ(xinput_thumb_y_from_hid(1000), static_cast<int16_t>(-1000));
    EXPECT_EQ(xinput_thumb_y_from_hid(-1000), static_cast<int16_t>(1000));
    EXPECT_EQ(xinput_thumb_y_from_hid(32767), static_cast<int16_t>(-32767));
    EXPECT_EQ(xinput_thumb_y_from_hid(static_cast<int16_t>(-32768)), static_cast<int16_t>(32767));
}
