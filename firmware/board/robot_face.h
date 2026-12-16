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
#include <string>
#include <esp_log.h>

namespace cardboard {
inline Mood emotion(const char* word) {
    if (!word) return Mood::Normal;
    auto is = [word](const char* s) { return strcmp(word, s) == 0; };
    if (is("star") || is("excited")) return Mood::Star;
    if (is("pet")) return Mood::Pet;
    if (is("search")) return Mood::Search;
    if (is("listen")) return Mood::Listen;
    if (is("think") || is("thinking")) return Mood::Think;
    if (is("speak")) return Mood::Speak;
    if (is("love")) return Mood::Love;
    if (is("wow")) return Mood::Wow;
    if (is("sleep")) return Mood::Sleep;
    if (is("wink")) return Mood::Wink;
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
    std::atomic<Mood> face{Mood::Auto};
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
        motion.show(face.exchange(Mood::Auto));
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

// Full-screen face with one temporary subtitle row during spoken replies.
class FaceDisplay : public OledDisplay {
    Head& head_;
    lv_obj_t* face_ = nullptr;
    lv_obj_t* subtitle_ = nullptr;
    int caption_height_ = 0;
    lv_timer_t* clock_ = nullptr;
    std::atomic<bool> system_prompt_{false};
    std::atomic<bool> thinking_{false};
    std::atomic<Mood> mood_{Mood::Normal};
    void refresh() {
        Mode mode = mode_now();
        head_.tick(mode);
        if (mode != Mode::Speak && caption_height_) set_caption(nullptr);
        auto visible = [](lv_obj_t* obj) {
            return obj && !lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN);
        };
        if (mode == Mode::Other || system_prompt_.load() ||
            visible(notification_label_) || visible(low_battery_popup_)) {
            lv_obj_add_flag(face_, LV_OBJ_FLAG_HIDDEN);
            return;
        }
        lv_obj_remove_flag(face_, LV_OBJ_FLAG_HIDDEN);
        auto& m = head_.motion;
        if (m.frame % 2 == 0 || m.age < 2) lv_obj_invalidate(face_);
    }
    void draw(lv_layer_t* layer) {
        const auto& m = head_.motion;
        const auto mode = m.previous;
        Mood mood = m.expression(mood_.load(), thinking_.load());
        int t = m.frame;
        int cycle = t % 119;
        bool blink = cycle < 3 || (t % 353 < 3);
        int look = m.gaze;
        if (mood == Mood::Search) look = ((t/9)%2 ? 8 : -8);
        if (mode == Mode::Rest && !m.stable && !look) {
            int phase = t % 280;
            look = phase >= 100 && phase < 126 ? 5 : phase >= 200 && phase < 218 ? -5 : 0;
        }
        int rise = (m.tilt / 25) + (mode == Mode::Rest && t % 85 < 36 ? 1 : 0);
        if (mood == Mood::Pet) rise = -std::min(t % 12, 12 - t % 12)/2;
        auto box = [&](int x, int y, int w, int h, int radius, bool ink = true) {
            if (caption_height_) {
                int available = 64 - caption_height_;
                int bottom = (y+h)*available/64;
                int top = y*available/64;
                y = caption_height_ + top;
                h = std::max(1, bottom-top);
                radius = std::min(radius, h/2);
            }
            lv_draw_rect_dsc_t d;
            lv_draw_rect_dsc_init(&d);
            d.bg_color = ink ? lv_color_black() : lv_color_white();
            d.bg_opa = LV_OPA_COVER;
            d.radius = radius;
            lv_area_t a{x, y, x+w-1, y+h-1};
            lv_draw_rect(layer, &d, &a);
        };
        // Rounded bean eyes, arch smiles and three slanted cheek marks.
        bool pet = mood == Mood::Pet;
        bool searching = mood == Mood::Search;
        bool thinking = mood == Mood::Think;
        bool talking = mood == Mood::Speak || (mode == Mode::Speak && !pet && !thinking && !searching);
        for (int side : {-1,1}) {
            int x = 64 + side * 24 + look;
            int y = 24 + rise;
            if (mood == Mood::Sleep || (mood == Mood::Wink && side > 0)) {
                box(x-8,y,16,3,1);
            } else if (pet || mood == Mood::Happy || mood == Mood::Sad || blink) {
                int dir = mood == Mood::Sad ? -1 : 1;
                box(x-4,y-4*dir,8,3,1);
                for (int sign : {-1,1}) {
                    box(x+sign*5-2,y-2*dir,4,3,1);
                    box(x+sign*8-2,y,4,4,1);
                }
                if (dir < 0) box(x+4,y+7,4,6,2);
            } else if (mood == Mood::Love) {
                box(x-11,y-8,11,12,5); box(x,y-8,11,12,5);
                box(x-8,y,16,7,3); box(x-4,y+5,8,5,3);
            } else if (mood == Mood::Star) {
                int r = (t/6)%2 ? 10 : 8;
                box(x-r,y-2,2*r,4,2); box(x-2,y-r,4,2*r,2);
                box(x-5,y-5,10,10,4);
            } else {
                int h = mood == Mood::Wow ? 30 : 24;
                box(x-7,y-h/2,14,h,5);
                if (mood == Mood::Angry) {
                    box(x-8,y-13,16,8,0,false);
                    box(x+side*4-5,y-10,10,3,1); box(x-side*4-5,y-7,10,3,1);
                }
            }
            if (!searching && mood != Mood::Sad && mood != Mood::Angry) {
                for (int i : {-5,0,5}) {
                    int cheek = x + side*14 + i;
                    box(cheek,41+rise,2,3,0); box(cheek-1,44+rise,2,3,0);
                }
            }
        }
        if (searching) {
            int dy = 12 + (t/5)%3;
            box(111,dy-3,3,5,1); box(108,dy,9,8,4); box(111,dy+2,3,4,1,false);
        }
        int x = 64 + look/2, y = 48 + rise;
        if (thinking) {
            for (int i=-2;i<=2;++i) {
                box(x+i*5-2,y+(i%2 ? -2 : 1),5,3,1);
                if(i<2) box(x+i*5+1,y,4,3,1);
            }
        } else if (talking || mood == Mood::Wow || searching || mood == Mood::Listen) {
            constexpr int lip[] = {4,9,14,8,4,12,7,4};
            int h = talking ? lip[(t/3)%8] : 14;
            int w = talking ? 18 : 10;
            box(x-w/2,y-h/2,w,h,5);
            if (h >= 6) box(x-w/2+2,y-h/2+2,w-4,h-4,4,false);
        } else if (pet) {
            for (int i : {-1,1}) {
                box(x+i*5-3,y+1,6,3,1);
                box(x+i*9-2,y-2,4,4,1);
            }
            box(x-3,y-2,6,4,2);
        } else {
            int dir = (mood == Mood::Sad || mood == Mood::Angry) ? -1 : 1;
            box(x-5,y+2*dir,10,3,1);
            for (int side : {-1,1}) {
                box(x+side*6-2,y,4,3,1);
                box(x+side*9-2,y-3*dir,4,4,1);
            }
        }
    }
    // Runs on the LVGL timer or with the display lock held.
    void set_caption(const char* text) {
        if (!subtitle_) return;
        if (!text || !*text) {
            if (!caption_height_) return;
            caption_height_ = 0;
            lv_obj_add_flag(subtitle_, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(subtitle_, "");
        } else {
            std::string line(text);
            for (auto& c : line) if (c == '\n' || c == '\r') c = ' ';
            const auto* font = lv_obj_get_style_text_font(subtitle_, LV_PART_MAIN);
            caption_height_ = std::clamp(int(font->line_height), 16, 20);
            lv_obj_set_height(subtitle_, caption_height_);
            lv_label_set_text(subtitle_, line.c_str());
            lv_obj_remove_flag(subtitle_, LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_invalidate(face_);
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
        lv_obj_set_pos(face_, 0, 0);
        lv_obj_set_size(face_, 128, 64);
        lv_obj_set_style_bg_color(face_, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(face_, LV_OPA_COVER, 0);
        lv_obj_add_flag(face_, LV_OBJ_FLAG_HIDDEN);
        subtitle_ = lv_label_create(face_);
        lv_obj_set_pos(subtitle_, 0, 0);
        lv_obj_set_width(subtitle_, 128);
        lv_obj_set_style_text_color(subtitle_, lv_color_black(), 0);
        lv_obj_set_style_text_align(subtitle_, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(subtitle_, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_anim_duration(subtitle_, lv_anim_speed_clamped(70, 300, 60000),
                                       LV_PART_MAIN);
        lv_label_set_text(subtitle_, "");
        lv_obj_add_flag(subtitle_, LV_OBJ_FLAG_HIDDEN);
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
        thinking_ = role && !strcmp(role,"user") && content && *content;
        bool system = role && !strcmp(role,"system") && content && *content;
        bool assistant = role && !strcmp(role,"assistant");
        Mode mode = mode_now();
        bool speaking = assistant && mode == Mode::Speak;
        bool prompt = system || (assistant && mode == Mode::Other && content);
        OledDisplay::SetChatMessage(role, prompt ? content : "");
        system_prompt_ = system;
        DisplayLockGuard guard(this);
        if (guard) set_caption(speaking ? content : nullptr);
    }
    void ClearChatMessages() override { SetChatMessage("system",""); }
};
} // namespace cardboard
