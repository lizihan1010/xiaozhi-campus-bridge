#pragma once
#include "robot_motion.h"
#include "display/oled_display.h"
#include "application.h"
#include "board_pins.h"
#include "settings.h"
#include <driver/ledc.h>
#include <driver/gpio.h>
#include <atomic>
#include <cstring>
#include <esp_log.h>

namespace cardboard {
inline Mood emotion(const char* word) {
    if (!word) return Mood::Normal;
    auto is = [word](const char* s) { return strcmp(word, s) == 0; };
    if (is("happy") || is("laughing") || is("funny") || is("confident")) return Mood::Happy;
    if (is("sad") || is("crying") || is("embarrassed") || is("confused")) return Mood::Sad;
    if (is("angry") || is("annoyed")) return Mood::Angry;
    if (is("surprised") || is("shocked") || is("scared")) return Mood::Wow;
    if (is("sleepy") || is("relaxed")) return Mood::Sleep;
    if (is("loving") || is("kissy") || is("blush")) return Mood::Love;
    if (is("winking") || is("silly")) return Mood::Wink;
    return Mood::Normal;
}

inline Mode mode_now() {
    switch (Application::GetInstance().GetDeviceState()) {
        case kDeviceStateIdle: return Mode::Rest;
        case kDeviceStateConnecting: return Mode::Ready;
        case kDeviceStateListening: return Mode::Listen;
        case kDeviceStateSpeaking: return Mode::Speak;
        default: return Mode::Other;
    }
}

class Head {
    bool running_ = false, initialized_ = false;
    int previous_pan_ = 10000, previous_tilt_ = 10000;
    int quiet_ = 0;
    static constexpr auto speed = LEDC_LOW_SPEED_MODE;
    static bool channel(int pin, ledc_channel_t ch) {
        ledc_channel_config_t cfg{};
        cfg.gpio_num = pin;
        cfg.channel = ch;
        cfg.speed_mode = speed;
        cfg.timer_sel = LEDC_TIMER_1;
        return ledc_channel_config(&cfg) == ESP_OK;
    }
    static bool write(ledc_channel_t ch, int angle) {
        return ledc_set_duty(speed, ch, Motion::duty(angle)) == ESP_OK &&
               ledc_update_duty(speed, ch) == ESP_OK;
    }
    void release() {
        if (!running_) return;
        ledc_stop(speed, LEDC_CHANNEL_0, 0);
        ledc_stop(speed, LEDC_CHANNEL_1, 0);
        running_ = false;
    }
public:
    Motion motion;
    std::atomic<bool> paused{false}, reverse{false};
    std::atomic<Gesture> command{Gesture::None};
    void init() {
        using namespace campus_board;
        Settings prefs("head");
        reverse = prefs.GetBool("reverse", false);
        paused = prefs.GetBool("paused", false);
        gpio_config_t ir{};
        ir.pin_bit_mask = (1ULL << kLeftInfrared) | (1ULL << kRightInfrared);
        ir.mode = GPIO_MODE_INPUT;
        ir.pull_up_en = GPIO_PULLUP_ENABLE;
        ledc_timer_config_t timer{};
        timer.speed_mode = speed;
        timer.duty_resolution = LEDC_TIMER_13_BIT;
        timer.timer_num = LEDC_TIMER_1;
        timer.freq_hz = 50;
        timer.clk_cfg = LEDC_AUTO_CLK;
        initialized_ = gpio_config(&ir) == ESP_OK && ledc_timer_config(&timer) == ESP_OK &&
                       channel(kPanServo, LEDC_CHANNEL_0) && channel(kTiltServo, LEDC_CHANNEL_1);
        ESP_LOGI("CampusHead", "motion-v1 servo init=%d paused=%d", int(initialized_), int(paused.load()));
    }
    void tick(Mode mode) {
        using namespace campus_board;
        int sensors = 0;
        if (initialized_) {
            if (!gpio_get_level(gpio_num_t(kLeftInfrared))) sensors |= 1;
            if (!gpio_get_level(gpio_num_t(kRightInfrared))) sensors |= 2;
        }
        motion.tick(mode, sensors, command.exchange(Gesture::None));
        if (!initialized_ || mode == Mode::Other || paused.load()) {
            release();
            previous_pan_ = previous_tilt_ = 10000;
            return;
        }
        int pan = reverse.load() ? -motion.pan : motion.pan;
        int tilt = motion.tilt;
        if (previous_pan_ != 10000)
            pan = std::clamp(pan, previous_pan_ - 30, previous_pan_ + 30);
        if (pan == previous_pan_ && tilt == previous_tilt_) {
            if (quiet_ < 35 && ++quiet_ == 35 && !pan && !tilt) release();
            return;
        }
        quiet_ = 0;
        running_ = true;
        if (!write(LEDC_CHANNEL_0, pan) || !write(LEDC_CHANNEL_1, tilt)) {
            release();
            initialized_ = false;
            ESP_LOGE("CampusHead", "PWM stopped");
        }
        previous_pan_ = pan;
        previous_tilt_ = tilt;
    }
};

// Draw directly on the existing monochrome LVGL layer. Keep the status bar and
// shrink the face into the original icon slot whenever subtitles are present.
class FaceDisplay : public OledDisplay {
    Head& head_;
    lv_obj_t* face_ = nullptr;
    lv_timer_t* clock_ = nullptr;
    std::atomic<bool> text_{false};
    std::atomic<Mood> mood_{Mood::Normal};
    bool small_ = false;
    void refresh() {
        Mode mode = mode_now();
        head_.tick(mode);
        if (mode == Mode::Other) {
            lv_obj_add_flag(face_, LV_OBJ_FLAG_HIDDEN);
            return;
        }
        lv_obj_remove_flag(face_, LV_OBJ_FLAG_HIDDEN);
        if (small_ != text_.load()) {
            small_ = !small_;
            lv_obj_set_width(face_, small_ ? 32 : 128);
        }
        auto& m = head_.motion;
        if (m.frame % 2 == 0 || m.age < 2) lv_obj_invalidate(face_);
    }
    void draw(lv_layer_t* layer) {
        const auto& m = head_.motion;
        const auto mode = m.previous;
        Mood mood = mood_.load();
        if (m.gesture == Gesture::Wink) mood = Mood::Wink;
        int t = m.frame;
        int cycle = t % 119;
        bool blink = cycle < 3 || (t % 353 < 3);
        int look = m.gaze;
        if (mode == Mode::Rest && !m.stable && !look) {
            int phase = t % 280;
            look = phase >= 100 && phase < 126 ? 5 : phase >= 200 && phase < 218 ? -5 : 0;
        }
        int rise = (m.tilt / 25) + (mode == Mode::Rest && t % 85 < 36 ? 1 : 0);
        auto box = [&](int x, int y, int w, int h, int radius, bool ink = true) {
            if (small_) {
                x = x / 4; w = std::max(1,w/4);
                y = (y + 24) / 2; h = std::max(1,h/2); radius /= 2;
            }
            lv_draw_rect_dsc_t d;
            lv_draw_rect_dsc_init(&d);
            d.bg_color = ink ? lv_color_black() : lv_color_white();
            d.bg_opa = LV_OPA_COVER;
            d.radius = radius;
            lv_area_t a{x, y+16, x+w-1, y+h+15};
            lv_draw_rect(layer, &d, &a);
        };
        for (int side : {-1,1}) {
            int x = 64 + side * 27 + look;
            int y = 18 + rise;
            if (blink || mood == Mood::Sleep || (mood == Mood::Wink && side > 0)) {
                box(x-10,y,21,4,2);
            } else if (mood == Mood::Happy || mood == Mood::Sad) {
                int dir = mood == Mood::Happy ? 1 : -1;
                box(x-6,y-3*dir,12,5,2);
                for (int sign : {-1,1}) box(x+sign*8-3,y,6,7,3);
                if (dir < 0) box(x+4,y+9,4,6,2);
            } else if (mood == Mood::Love) {
                box(x-11,y-8,11,12,5); box(x,y-8,11,12,5);
                box(x-8,y,16,7,3); box(x-4,y+5,8,5,3);
            } else {
                int h = mood == Mood::Wow ? 26 : mode == Mode::Listen ? 24 : 20;
                box(x-8,y-h/2,16,h,7);
                box(x-4,y-h/2+4,5,5,2,false);
                if (mood == Mood::Angry) {
                    box(x-10,y-12,20,6,0,false);
                    box(x-10,y-11,20,3,1); box(x-side*6-4,y-9,8,4,1);
                }
            }
            if (!small_ && (mood == Mood::Love || mood == Mood::Happy || mood == Mood::Wink)) {
                box(x-5,y+11,3,5,1); box(x+1,y+11,3,5,1);
            }
        }
        int x = 64 + look/2, y = 34 + rise;
        if (mode == Mode::Speak || mood == Mood::Wow) {
            constexpr int lip[] = {3,7,10,6,4,8,5,3};
            int h = mode == Mode::Speak ? lip[(t/2)%8] : 10;
            box(x-7,y-h/2,14,h,5);
            if (h >= 8) box(x-3,y+1,6,2,1,false);
        } else if (mode == Mode::Listen) {
            for (int i=-2;i<=2;++i) {
                int h = 3 + (t/2 + (i+2)*3)%8;
                box(x+i*5-1,y-h/2,3,h,1);
            }
        } else {
            box(x-7,y,14,4,2);
            for (int side : {-1,1}) box(x+side*8-2,y+(mood == Mood::Sad ? 2 : -3),5,5,2);
        }
    }
public:
    FaceDisplay(Head& head, esp_lcd_panel_io_handle_t io, esp_lcd_panel_handle_t panel,
                int w, int h, bool mx, bool my) : OledDisplay(io,panel,w,h,mx,my), head_(head) {}
    void SetupUI() override {
        if (face_) return;
        OledDisplay::SetupUI();
        DisplayLockGuard guard(this);
        if (!guard) return;
        face_ = lv_obj_create(lv_screen_active());
        lv_obj_remove_style_all(face_);
        lv_obj_set_pos(face_, 0, 16);
        lv_obj_set_size(face_, 128, 48);
        lv_obj_set_style_bg_color(face_, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(face_, LV_OPA_COVER, 0);
        lv_obj_add_flag(face_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_event_cb(face_, [](lv_event_t* e) {
            static_cast<FaceDisplay*>(lv_event_get_user_data(e))->draw(lv_event_get_layer(e));
        }, LV_EVENT_DRAW_MAIN, this);
        clock_ = lv_timer_create([](lv_timer_t* timer) {
            static_cast<FaceDisplay*>(lv_timer_get_user_data(timer))->refresh();
        }, 40, this);
    }
    ~FaceDisplay() override {
        DisplayLockGuard guard(this);
        if (guard && clock_) lv_timer_delete(clock_);
        if (guard && face_) lv_obj_delete(face_);
    }
    bool SetEmotion(const char* word) override {
        mood_ = emotion(word);
        return true;
    }
    void SetChatMessage(const char* role, const char* content) override {
        text_ = content && *content;
        OledDisplay::SetChatMessage(role, content ? content : "");
    }
    void ClearChatMessages() override { SetChatMessage("system",""); }
};
} // namespace cardboard
