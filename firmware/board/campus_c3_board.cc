#include "wifi_board.h"
#include "codecs/no_audio_codec.h"
#include "display/oled_display.h"
#include "application.h"
#include "button.h"
#include "led/single_led.h"
#include "config.h"
#include "water798_mcp.h"
#include "robot_face.h"
#include "lamp.h"
#include "desk_wifi.h"
#include "desk_usb.h"

#include <driver/i2c_master.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_log.h>
#include <esp_wifi.h>

class CampusC3Board : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    Display* display_ = nullptr;
    cardboard::Head head_;
    Button boot_button_;

    void InitializeDisplay() {
        i2c_master_bus_config_t bus = {};
        bus.i2c_port = I2C_NUM_0;
        bus.sda_io_num = DISPLAY_SDA_PIN;
        bus.scl_io_num = DISPLAY_SCL_PIN;
        bus.clk_source = I2C_CLK_SRC_DEFAULT;
        bus.glitch_ignore_cnt = 7;
        bus.flags.enable_internal_pullup = 1;
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus, &i2c_bus_));

        esp_lcd_panel_io_i2c_config_t io = {};
        io.dev_addr = 0x3c;
        io.scl_speed_hz = 400000;
        io.control_phase_bytes = 1;
        io.dc_bit_offset = 6;
        io.lcd_cmd_bits = 8;
        io.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus_, &io, &panel_io_));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = GPIO_NUM_NC;
        panel_config.bits_per_pixel = 1;
        esp_lcd_panel_ssd1306_config_t vendor = {};
        vendor.height = DISPLAY_HEIGHT;
        panel_config.vendor_config = &vendor;
        ESP_ERROR_CHECK(esp_lcd_new_panel_ssd1306(panel_io_, &panel_config, &panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_));
        if (esp_lcd_panel_init(panel_) != ESP_OK) {
            display_ = new NoDisplay();
            return;
        }
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_, true));
        display_ = new cardboard::FaceDisplay(head_, panel_io_, panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                   DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);
    }

    void InitializeButtons() {
        boot_button_.OnLongPress([this]() {
            bool paused = !head_.paused.load();
            head_.paused = paused;
            Application::GetInstance().Schedule([this, paused]() {
                Settings("head", true).SetBool("paused", paused);
                display_->ShowNotification(paused ? "舵机暂停" : "舵机开启");
            });
        });
        boot_button_.OnDoubleClick([this]() {
            bool reverse = !head_.reverse.load();
            head_.command = cardboard::Gesture::Center;
            head_.reverse = reverse;
            Application::GetInstance().Schedule([this, reverse]() {
                Settings("head", true).SetBool("reverse", reverse);
                display_->ShowNotification(reverse ? "左右反向" : "左右正常");
            });
        });
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
            } else {
                app.ToggleChatState();
            }
        });
    }

    void RegisterGestures() {
        McpServer::GetInstance().AddTool("self.robot.expression",
            "切换屏幕表情约六秒。face 可选 happy 开心、star 星星眼、love 爱心、wink 单眨、sad 伤心、angry 生气、wow 惊讶、sleep 困困、pet 摸头、search 寻找、listen 聆听、think 思考、speak 说话、normal 恢复自动。",
            PropertyList({Property("face", kPropertyTypeString)}),
            [this](const PropertyList& args) -> ReturnValue {
                using cardboard::Mood;
                auto name = args["face"].value<std::string>();
                Mood face = cardboard::emotion(name.c_str());
                if (face == Mood::Normal && name != "normal" && name != "neutral")
                    return std::string("没有这个表情。");
                head_.face = face;
                return std::string("已安排切换表情。");
            });
        McpServer::GetInstance().AddTool("self.robot.gesture",
            "让机器人做一次动作。action 可选 nod 点头、shake 摇头、left 向左看、right 向右看、center 回正、wink 眨眼。",
            PropertyList({Property("action", kPropertyTypeString)}),
            [this](const PropertyList& args) -> ReturnValue {
                using cardboard::Gesture;
                auto name = args["action"].value<std::string>();
                Gesture g = name == "nod" ? Gesture::Nod : name == "shake" ? Gesture::Shake :
                            name == "left" ? Gesture::Left : name == "right" ? Gesture::Right :
                            name == "center" ? Gesture::Center : name == "wink" ? Gesture::Wink :
                            Gesture::None;
                if (g == Gesture::None) return std::string("不支持这个动作。");
                if (head_.paused.load() && g != Gesture::Wink)
                    return std::string("舵机暂停中，长按 BOOT 恢复。");
                head_.command = g;
                return std::string("已安排动作。");
            });
    }

public:
    CampusC3Board() : boot_button_(BOOT_BUTTON_GPIO, false, 2000) {
        lamp::begin();
        head_.init();
        InitializeDisplay();
        InitializeButtons();
        water798::RegisterWaterTools();
        RegisterGestures();
        McpServer::GetInstance().AddTool("self.lamp.toggle",
            "用户明确要求开灯、关灯或切换房间灯时，模拟按一次原装遥控器。灯无状态反馈，不能保证开或关。每次请求最多调用一次，不重试，查询状态不调用。",
            PropertyList(), [](const PropertyList&) -> ReturnValue {
                std::string r = lamp::toggle();
                if (r == "queued") return std::string("已请求切换一次，请看灯光确认。");
                if (r == "busy") return std::string("操作过快，未再次发送，请观察灯光。");
                return std::string("灯控未就绪或发送失败，请检查固件，不要自动重试。");
            });
        desk::begin(&head_);
    }

    // A desk controller must stay reachable between voice sessions.
    void SetPowerSaveLevel(PowerSaveLevel) override {
        WifiBoard::SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
        KeepWifiAwake();
    }

    static void KeepWifiAwake() {
        auto err = esp_wifi_set_ps(WIFI_PS_NONE);
        ESP_LOGI("CampusC3", "Desk Wi-Fi low latency v2: %s", esp_err_to_name(err));
    }

    void SetNetworkEventCallback(NetworkEventCallback cb) override {
        WifiBoard::SetNetworkEventCallback([this, cb](NetworkEvent event, const std::string& data) {
            if (event == NetworkEvent::Scanning || event == NetworkEvent::Connecting ||
                event == NetworkEvent::Connected || event == NetworkEvent::WifiConfigModeEnter) {
                auto err = esp_wifi_set_max_tx_power(34);
                ESP_LOGI("CampusC3", "WiFi TX limit requested 8.5 dBm: %s", esp_err_to_name(err));
            }
            if (event == NetworkEvent::Connected) {
                KeepWifiAwake();
                desk_wifi::begin(&head_);
            }
            if (cb) cb(event, data);
        });
    }

    Led* GetLed() override {
        static SingleLed led(BUILTIN_LED_GPIO);
        return &led;
    }

    Display* GetDisplay() override { return display_; }

    AudioCodec* GetAudioCodec() override {
        static NoAudioCodecDuplex codec(AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
                                        AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS,
                                        AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN);
        return &codec;
    }
};

DECLARE_BOARD(CampusC3Board);
