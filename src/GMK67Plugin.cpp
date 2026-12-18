#include "GMK67Plugin.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <QApplication>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

#ifndef GMK67_PLUGIN_VERSION
#define GMK67_PLUGIN_VERSION "0.3.0"
#endif

#ifndef GMK67_PLUGIN_COMMIT
#define GMK67_PLUGIN_COMMIT ""
#endif

#define NA  0xFFFFFFFF

struct GMK67Key
{
    const char*     name;
    unsigned int    light_index;
};

/*---------------------------------------------------------*\
| Verified 5 x 15 grid for Zuoya GMK67 (65%, 66 keys).      |
\*---------------------------------------------------------*/
static const GMK67Key gmk67_grid[5][15] =
{
    /* Row 0: Esc, 1-=, Backspace */
    { {"Key: Escape", 1}, {"Key: 1", 20}, {"Key: 2", 21}, {"Key: 3", 22}, {"Key: 4", 23}, {"Key: 5", 24}, {"Key: 6", 25}, {"Key: 7", 26},
      {"Key: 8", 27}, {"Key: 9", 28}, {"Key: 0", 29}, {"Key: -", 30}, {"Key: =", 31}, {"Key: Backspace", 103}, {nullptr, 0} },
    /* Row 1: Tab, Q-], \, Delete */
    { {"Key: Tab", 37}, {"Key: Q", 38}, {"Key: W", 39}, {"Key: E", 40}, {"Key: R", 41}, {"Key: T", 42}, {"Key: Y", 43}, {"Key: U", 44},
      {"Key: I", 45}, {"Key: O", 46}, {"Key: P", 47}, {"Key: [", 48}, {"Key: ]", 49}, {"Key: \\ (ANSI)", 67}, {"Key: Delete", 119} },
    /* Row 2: Caps, A-', Enter, Page Up */
    { {"Key: Caps Lock", 55}, {"Key: A", 56}, {"Key: S", 57}, {"Key: D", 58}, {"Key: F", 59}, {"Key: G", 60}, {"Key: H", 61}, {"Key: J", 62},
      {"Key: K", 63}, {"Key: L", 64}, {"Key: ;", 65}, {"Key: '", 66}, {"Key: Enter", 85}, {nullptr, 0}, {"Key: Page Up", 118} },
    /* Row 3: LShift, Z-/, RShift, Up, Page Down */
    { {"Key: Left Shift", 73}, {"Key: Z", 74}, {"Key: X", 75}, {"Key: C", 76}, {"Key: V", 77}, {"Key: B", 78}, {"Key: N", 79}, {"Key: M", 80},
      {"Key: ,", 81}, {"Key: .", 82}, {"Key: /", 83}, {"Key: Right Shift", 84}, {nullptr, 0}, {"Key: Up Arrow", 101}, {"Key: Page Down", 121} },
    /* Row 4: LCtrl, Win, LAlt, Space, RAlt, Fn, Left, Down, Right */
    { {"Key: Left Control", 91}, {"Key: Left Windows", 92}, {"Key: Left Alt", 93}, {nullptr, 0}, {nullptr, 0}, {nullptr, 0}, {"Key: Space", 94}, {nullptr, 0},
      {nullptr, 0}, {"Key: Right Alt", 95}, {"Key: Right Fn", 96}, {nullptr, 0}, {"Key: Left Arrow", 99}, {"Key: Down Arrow", 100}, {"Key: Right Arrow", 102} },
};

struct GMK67Effect
{
    const char*     name;
    std::uint8_t    value;
    bool            has_random;
    std::uint8_t    fixed_speed;
    bool            has_direction;
};

static const GMK67Effect gmk67_effects[] =
{
    { "Static",     0x01, false, 0x0B, false },
    { "SingleOn",   0x02, false, 0x06, false },
    { "SingleOff",  0x03, false, 0x06, false },
    { "Glittering", 0x04, true,  0,    false },
    { "Falling",    0x05, true,  0,    false },
    { "Colourful",  0x06, true,  0x10, false },
    { "Breath",     0x07, true,  0,    false },
    { "Spectrum",   0x08, true,  0x01, false },
    { "Outward",    0x09, true,  0,    false },
    { "Scrolling",  0x0A, true,  0x03, true  },
    { "Rolling",    0x0B, true,  0,    false },
    { "Rotating",   0x0C, true,  0,    false },
    { "Explode",    0x0D, true,  0,    false },
    { "Launch",     0x0E, true,  0x01, false },
    { "Ripples",    0x0F, true,  0x01, false },
    { "Flowing",    0x10, true,  0,    false },
    { "Pulsating",  0x11, true,  0,    false },
    { "Tilt",       0x12, true,  0,    false },
    { "Shuttle",    0x13, true,  0,    false },
};

#define GMK67_MODE_DIRECT   0x80
#define GMK67_MODE_OFF      0x00

static void CallbackUpdateLEDs(void* plugin)
{
    ((GMK67Plugin*)plugin)->UpdateLEDs();
}

static void CallbackUpdateZoneLEDs(void* plugin, int)
{
    ((GMK67Plugin*)plugin)->UpdateLEDs();
}

static void CallbackSaveMode(void* plugin)
{
    ((GMK67Plugin*)plugin)->SaveMode();
}

static void CallbackUpdateMode(void* plugin)
{
    ((GMK67Plugin*)plugin)->UpdateMode();
}

static void CallbackUpdateZoneMode(void* plugin, int)
{
    ((GMK67Plugin*)plugin)->UpdateMode();
}

static QString StatusText(bool connected, const std::string& path)
{
    if(connected)
    {
        return QString("Zuoya GMK67: Connected (%1)\nVID:PID 05AC:024F (hfd.cn, stock firmware, wired USB — 60+ FPS pipelined streaming)")
            .arg(QString::fromStdString(path));
    }
    return QString("Zuoya GMK67: Disconnected\nConnect keyboard via USB cable in wired mode.");
}

static QImage LoadPluginIcon(int size)
{
    QImage img(":/icon.png");
    if(!img.isNull())
    {
        return img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    QImage fallback(size, size, QImage::Format_ARGB32_Premultiplied);
    fallback.fill(QColor(0x06, 0xB6, 0xD4));
    return fallback;
}

GMK67Plugin::~GMK67Plugin()
{
}

OpenRGBPluginInfo GMK67Plugin::GetPluginInfo()
{
    OpenRGBPluginInfo info;

    info.Name            = "Zuoya GMK67";
    info.Description     = "Per-key 60+ FPS lighting & calibration for Zuoya GMK67 (05AC:024F, hfd.cn) on stock firmware";
    info.Version         = GMK67_PLUGIN_VERSION;
    info.Commit          = GMK67_PLUGIN_COMMIT;
    info.URL             = "https://github.com/ZiadAbdelati/openrgb-gmk67-plugin";
    info.Icon            = LoadPluginIcon(64);
    info.Location        = OPENRGB_PLUGIN_LOCATION_INFORMATION;
    info.Label           = "GMK67";
    info.TabIcon         = LoadPluginIcon(16);
    info.ProtocolVersion = 0;

    return(info);
}

unsigned int GMK67Plugin::GetPluginAPIVersion()
{
    return(OPENRGB_PLUGIN_API_VERSION);
}

void GMK67Plugin::RebuildLUT()
{
    std::lock_guard<std::mutex> guard(cal_mutex);
    double g  = std::clamp(calibration.gamma, 0.5, 4.0);
    double kr = std::clamp(calibration.gain_r, 0.0, 1.0);
    double kg = std::clamp(calibration.gain_g, 0.0, 1.0);
    double kb = std::clamp(calibration.gain_b, 0.0, 1.0);

    for(int i = 0; i < 256; i++)
    {
        double lin = std::pow(i / 255.0, g);
        int r  = (int)std::lround(lin * kr * 254.0);
        int gr = (int)std::lround(lin * kg * 254.0);
        int b  = (int)std::lround(lin * kb * 254.0);

        /* Preserve non-zero visibility for very dim non-zero inputs */
        if(i > 0 && kr > 0.0 && r  == 0) r  = 1;
        if(i > 0 && kg > 0.0 && gr == 0) gr = 1;
        if(i > 0 && kb > 0.0 && b  == 0) b  = 1;

        lut_r[i] = (std::uint8_t)std::clamp(r,  0, 254);
        lut_g[i] = (std::uint8_t)std::clamp(gr, 0, 254);
        lut_b[i] = (std::uint8_t)std::clamp(b,  0, 254);
    }
}

void GMK67Plugin::ApplyCalibration(double gamma, double r, double g, double b)
{
    {
        std::lock_guard<std::mutex> guard(cal_mutex);
        calibration.gamma  = gamma;
        calibration.gain_r = r;
        calibration.gain_g = g;
        calibration.gain_b = b;
    }
    RebuildLUT();
    SaveSettings();

    if(controller)
    {
        int active = controller->GetActiveMode();
        if(active == 0)
        {
            UpdateLEDs();
        }
        else if(active > 0)
        {
            UpdateMode();
        }
    }
}

void GMK67Plugin::Load(OpenRGBPluginAPIInterface* plugin_api_ptr)
{
    api = plugin_api_ptr;

    nlohmann::json settings = LoadSettings();
    frame_interval_ms   = std::clamp<unsigned int>(settings["frame_interval_ms"].get<unsigned int>(), 0, 1000);
    live_pages          = std::clamp<unsigned int>(settings["live_pages"].get<unsigned int>(), 5, 8);
    pipeline_stagger_us = std::clamp<unsigned int>(settings["pipeline_stagger_us"].get<unsigned int>(), 400, 1800);
    {
        std::lock_guard<std::mutex> guard(cal_mutex);
        calibration.gamma  = settings["gamma"].get<double>();
        calibration.gain_r = settings["gain_r"].get<double>();
        calibration.gain_g = settings["gain_g"].get<double>();
        calibration.gain_b = settings["gain_b"].get<double>();
    }
    RebuildLUT();

    device = new GMK67Device(frame_interval_ms, live_pages, pipeline_stagger_us,
                             [this](bool connected) { OnConnectionChanged(connected); });

    RGBController_Setup setup{};

    setup.name          = "Zuoya GMK67";
    setup.vendor        = "Zuoya";
    setup.description   = "Zuoya GMK67 (stock firmware, wired USB)";
    setup.location      = "HID: 05AC:024F (hfd.cn)";
    setup.serial        = "";
    setup.version       = "";
    setup.type          = DEVICE_TYPE_KEYBOARD;
    setup.flags         = CONTROLLER_FLAG_VIRTUAL;
    setup.active_mode   = 0;

    mode direct;
    direct.name             = "Direct";
    direct.value            = GMK67_MODE_DIRECT;
    direct.flags            = MODE_FLAG_HAS_PER_LED_COLOR | MODE_FLAG_HAS_BRIGHTNESS | MODE_FLAG_MANUAL_SAVE;
    direct.color_mode       = MODE_COLORS_PER_LED;
    direct.brightness_min   = 0;
    direct.brightness_max   = 15;
    direct.brightness       = 15;
    setup.modes.push_back(direct);

    for(const GMK67Effect& effect : gmk67_effects)
    {
        mode m;
        m.name              = effect.name;
        m.value             = effect.value;
        m.flags             = MODE_FLAG_HAS_MODE_SPECIFIC_COLOR | MODE_FLAG_HAS_BRIGHTNESS;
        m.color_mode        = MODE_COLORS_MODE_SPECIFIC;
        m.colors_min        = 1;
        m.colors_max        = 1;
        m.colors.push_back(ToRGBColor(255, 0, 0));
        m.brightness_min    = 0;
        m.brightness_max    = 15;
        m.brightness        = 15;

        if(effect.has_random)
        {
            m.flags        |= MODE_FLAG_HAS_RANDOM_COLOR;
            m.color_mode    = MODE_COLORS_RANDOM;
        }
        if(effect.fixed_speed == 0)
        {
            m.flags        |= MODE_FLAG_HAS_SPEED;
            m.speed_min     = 0;
            m.speed_max     = 15;
            m.speed         = 10;
        }
        if(effect.has_direction)
        {
            m.flags        |= MODE_FLAG_HAS_DIRECTION_LR | MODE_FLAG_HAS_DIRECTION_UD;
            m.direction     = MODE_DIRECTION_UP;
        }
        setup.modes.push_back(m);
    }

    mode off;
    off.name                = "Off";
    off.value               = GMK67_MODE_OFF;
    off.flags               = 0;
    off.color_mode          = MODE_COLORS_NONE;
    setup.modes.push_back(off);

    unsigned int map[5 * 15];
    unsigned int led_idx = 0;

    for(unsigned int row = 0; row < 5; row++)
    {
        for(unsigned int col = 0; col < 15; col++)
        {
            const GMK67Key& key = gmk67_grid[row][col];

            if(key.name == nullptr)
            {
                map[row * 15 + col] = NA;
                continue;
            }

            led new_led;
            new_led.name    = key.name;
            new_led.value   = key.light_index;
            setup.leds.push_back(new_led);
            light_indices.push_back((std::uint8_t)key.light_index);

            map[row * 15 + col] = led_idx++;
        }
    }

    zone keyboard;
    keyboard.name       = "Keyboard";
    keyboard.type       = ZONE_TYPE_MATRIX;
    keyboard.leds_count = led_idx;
    keyboard.leds_min   = led_idx;
    keyboard.leds_max   = led_idx;
    keyboard.matrix_map.Set(5, 15, map);
    setup.zones.push_back(keyboard);

    setup.object_ptr            = this;
    setup.DeviceUpdateLEDs      = CallbackUpdateLEDs;
    setup.DeviceUpdateZoneLEDs  = CallbackUpdateZoneLEDs;
    setup.DeviceUpdateSingleLED = CallbackUpdateZoneLEDs;
    setup.DeviceUpdateMode      = CallbackUpdateMode;
    setup.DeviceUpdateZoneMode  = CallbackUpdateZoneMode;
    setup.DeviceSaveMode        = CallbackSaveMode;

    controller = api->CreateVirtualRGBController(&setup);
    api->RegisterVirtualRGBControllerInThread(controller);
}

nlohmann::json GMK67Plugin::LoadSettings()
{
    nlohmann::json defaults = {
        { "frame_interval_ms", 0 },
        { "live_pages", 5 },
        { "pipeline_stagger_us", 1100 },
        { "gamma", 2.0 },
        { "gain_r", 1.00 },
        { "gain_g", 0.95 },
        { "gain_b", 0.38 }
    };
    nlohmann::json   settings = defaults;
    filesystem::path dir      = api->GetConfigurationDirectory() / "plugins" / "settings";
    filesystem::path path     = dir / "ZuoyaGMK67.json";
    bool need_write           = false;

    std::ifstream in(path);
    if(in.is_open())
    {
        try
        {
            nlohmann::json parsed = nlohmann::json::parse(in);
            if(parsed.is_object())
            {
                for(const char* k : { "frame_interval_ms", "live_pages", "pipeline_stagger_us" })
                {
                    if(parsed.contains(k) && parsed[k].is_number_unsigned())
                        settings[k] = parsed[k];
                    else need_write = true;
                }

                for(const char* k : { "gamma", "gain_r", "gain_g", "gain_b" })
                {
                    if(parsed.contains(k) && parsed[k].is_number())
                        settings[k] = parsed[k];
                    else need_write = true;
                }
            }
        }
        catch(...)
        {
            need_write = true;
        }
    }
    else
    {
        need_write = true;
    }

    if(need_write)
    {
        std::error_code ec;
        filesystem::create_directories(dir, ec);
        std::ofstream out(path);
        if(out.is_open())
        {
            out << settings.dump(4) << "\n";
        }
    }

    return(settings);
}

void GMK67Plugin::SaveSettings()
{
    if(!api)
    {
        return;
    }

    ColorCalibration cal;
    {
        std::lock_guard<std::mutex> guard(cal_mutex);
        cal = calibration;
    }

    nlohmann::json settings = {
        { "frame_interval_ms", frame_interval_ms },
        { "live_pages", live_pages },
        { "pipeline_stagger_us", pipeline_stagger_us },
        { "gamma", cal.gamma },
        { "gain_r", cal.gain_r },
        { "gain_g", cal.gain_g },
        { "gain_b", cal.gain_b }
    };

    filesystem::path dir  = api->GetConfigurationDirectory() / "plugins" / "settings";
    filesystem::path path = dir / "ZuoyaGMK67.json";
    std::error_code ec;
    filesystem::create_directories(dir, ec);
    std::ofstream out(path);
    if(out.is_open())
    {
        out << settings.dump(4) << "\n";
    }
}

QWidget* GMK67Plugin::GetWidget()
{
    QWidget* root = new QWidget();
    QVBoxLayout* vbox = new QVBoxLayout(root);
    vbox->setContentsMargins(16, 16, 16, 16);
    vbox->setSpacing(12);

    QLabel* label = new QLabel(StatusText(device && device->IsConnected(), device ? device->GetDevicePath() : ""), root);
    status_label = label;
    vbox->addWidget(label);

    QGroupBox* box = new QGroupBox("White Balance && Gamma Calibration (live)", root);
    QFormLayout* form = new QFormLayout(box);

    ColorCalibration cal;
    {
        std::lock_guard<std::mutex> guard(cal_mutex);
        cal = calibration;
    }

    auto makeRow = [&](int minv, int maxv, int val, const QString& fmt, QSlider*& outSlider, QLabel*& outVal) -> QWidget*
    {
        QWidget* row = new QWidget(box);
        QHBoxLayout* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        outSlider = new QSlider(Qt::Horizontal, row);
        outSlider->setRange(minv, maxv);
        outSlider->setValue(val);
        outVal = new QLabel(fmt, row);
        outVal->setMinimumWidth(48);
        h->addWidget(outSlider);
        h->addWidget(outVal);
        return row;
    };

    QSlider *sR, *sG, *sB, *sGam;
    QLabel  *lR, *lG, *lB, *lGam;

    form->addRow("Red Gain:",   makeRow(0, 100, (int)std::lround(cal.gain_r * 100), QString("%1%").arg((int)std::lround(cal.gain_r * 100)), sR, lR));
    form->addRow("Green Gain:", makeRow(0, 100, (int)std::lround(cal.gain_g * 100), QString("%1%").arg((int)std::lround(cal.gain_g * 100)), sG, lG));
    form->addRow("Blue Gain:",  makeRow(0, 100, (int)std::lround(cal.gain_b * 100), QString("%1%").arg((int)std::lround(cal.gain_b * 100)), sB, lB));
    form->addRow("Gamma:",      makeRow(10, 28, (int)std::lround(cal.gamma * 10),   QString::number(cal.gamma, 'f', 1), sGam, lGam));

    auto onChanged = [this, sR, sG, sB, sGam, lR, lG, lB, lGam]()
    {
        lR->setText(QString("%1%").arg(sR->value()));
        lG->setText(QString("%1%").arg(sG->value()));
        lB->setText(QString("%1%").arg(sB->value()));
        lGam->setText(QString::number(sGam->value() / 10.0, 'f', 1));
        ApplyCalibration(sGam->value() / 10.0, sR->value() / 100.0, sG->value() / 100.0, sB->value() / 100.0);
    };

    QObject::connect(sR,   &QSlider::valueChanged, this, onChanged);
    QObject::connect(sG,   &QSlider::valueChanged, this, onChanged);
    QObject::connect(sB,   &QSlider::valueChanged, this, onChanged);
    QObject::connect(sGam, &QSlider::valueChanged, this, onChanged);

    QHBoxLayout* btns = new QHBoxLayout();
    QPushButton* btnDef = new QPushButton("Neutral White Default", box);
    QPushButton* btnRaw = new QPushButton("Raw (No Correction)", box);
    btns->addWidget(btnDef);
    btns->addWidget(btnRaw);
    btns->addStretch();
    form->addRow("", btns);

    QObject::connect(btnDef, &QPushButton::clicked, this, [sR, sG, sB, sGam]() {
        sR->setValue(100);
        sG->setValue(95);
        sB->setValue(38);
        sGam->setValue(20);
    });
    QObject::connect(btnRaw, &QPushButton::clicked, this, [sR, sG, sB, sGam]() {
        sR->setValue(100);
        sG->setValue(100);
        sB->setValue(100);
        sGam->setValue(10);
    });

    vbox->addWidget(box);
    vbox->addStretch();
    return(root);
}

void GMK67Plugin::OnConnectionChanged(bool connected)
{
    QPointer<QLabel> label = status_label;
    std::string path = device ? device->GetDevicePath() : "";
    QMetaObject::invokeMethod(qApp, [label, connected, path]()
    {
        if(label)
        {
            label->setText(StatusText(connected, path));
        }
    }, Qt::QueuedConnection);

    if(connected)
    {
        applied_mode = -1;
        UpdateMode();
    }
}

QMenu* GMK67Plugin::GetTrayMenu()
{
    return(nullptr);
}

void GMK67Plugin::Unload()
{
    if(controller)
    {
        api->UnregisterVirtualRGBController(controller);
    }

    delete device;
    device = nullptr;

    if(controller)
    {
        api->DeleteVirtualRGBController(controller);
        controller = nullptr;
    }
}

void GMK67Plugin::UpdateLEDs()
{
    if(!controller || !device)
    {
        return;
    }

    int active = controller->GetActiveMode();
    if(active < 0 || controller->GetModeColorMode(active) != MODE_COLORS_PER_LED)
    {
        return;
    }

    std::array<std::uint8_t, 256> r_map, g_map, b_map;
    {
        std::lock_guard<std::mutex> guard(cal_mutex);
        r_map = lut_r;
        g_map = lut_g;
        b_map = lut_b;
    }

    std::vector<std::uint8_t> frame(live_pages * 64, 0);

    for(std::size_t led_idx = 0; led_idx < light_indices.size() && led_idx * 4 + 3 < frame.size(); led_idx++)
    {
        RGBColor color = controller->GetColor((unsigned int)led_idx);

        frame[led_idx * 4 + 0] = light_indices[led_idx];
        frame[led_idx * 4 + 1] = r_map[RGBGetRValue(color)];
        frame[led_idx * 4 + 2] = g_map[RGBGetGValue(color)];
        frame[led_idx * 4 + 3] = b_map[RGBGetBValue(color)];
    }

    device->QueueLive(frame);
}

void GMK67Plugin::SaveMode()
{
    if(!controller || !device)
    {
        return;
    }

    int active = controller->GetActiveMode();
    if(active < 0 || controller->GetModeColorMode(active) != MODE_COLORS_PER_LED)
    {
        return;
    }

    device->QueueSave(BuildSaveArea());
}

std::vector<std::uint8_t> GMK67Plugin::BuildSaveArea()
{
    std::array<std::uint8_t, 256> r_map, g_map, b_map;
    {
        std::lock_guard<std::mutex> guard(cal_mutex);
        r_map = lut_r;
        g_map = lut_g;
        b_map = lut_b;
    }

    std::vector<std::uint8_t> area(576, 0);

    for(std::size_t led_idx = 0; led_idx < light_indices.size(); led_idx++)
    {
        unsigned int light_index = light_indices[led_idx];
        if(light_index >= 143)
        {
            continue;
        }
        RGBColor color = controller->GetColor((unsigned int)led_idx);

        area[light_index * 4 + 0] = (std::uint8_t)light_index;
        area[light_index * 4 + 1] = r_map[RGBGetRValue(color)];
        area[light_index * 4 + 2] = g_map[RGBGetGValue(color)];
        area[light_index * 4 + 3] = b_map[RGBGetBValue(color)];
    }

    area[574] = 0xAA;
    area[575] = 0x55;

    return(area);
}

void GMK67Plugin::UpdateMode()
{
    if(!controller || !device)
    {
        return;
    }

    int active = controller->GetActiveMode();
    if(active < 0)
    {
        return;
    }

    applied_mode.exchange(active);

    std::vector<std::uint8_t> page(16, 0);
    page[14] = 0xAA;
    page[15] = 0x55;

    if(active == 0)
    {
        page[0]  = GMK67_MODE_DIRECT;
        page[8]  = 0x01;
        page[9]  = (std::uint8_t)(controller->GetModeBrightness(active) + 1);
        page[10] = 0x0F;
        device->QueueModePage(page, true);
        UpdateLEDs();
        return;
    }

    if((unsigned int)active > sizeof(gmk67_effects) / sizeof(gmk67_effects[0]))
    {
        page[0]  = GMK67_MODE_OFF;
        page[9]  = 0x01;
        page[10] = 0x01;
        device->QueueModePage(page, false);
        return;
    }

    std::array<std::uint8_t, 256> r_map, g_map, b_map;
    {
        std::lock_guard<std::mutex> guard(cal_mutex);
        r_map = lut_r;
        g_map = lut_g;
        b_map = lut_b;
    }

    const GMK67Effect& effect = gmk67_effects[active - 1];
    RGBColor color = controller->GetModeColor(active, 0);

    page[0]  = effect.value;
    page[1]  = r_map[RGBGetRValue(color)];
    page[2]  = g_map[RGBGetGValue(color)];
    page[3]  = b_map[RGBGetBValue(color)];
    page[8]  = (effect.has_random && controller->GetModeColorMode(active) == MODE_COLORS_RANDOM) ? 1 : 0;
    page[9]  = (std::uint8_t)(controller->GetModeBrightness(active) + 1);
    page[10] = effect.fixed_speed ? effect.fixed_speed : (std::uint8_t)(controller->GetModeSpeed(active) + 1);
    page[11] = effect.has_direction ? (std::uint8_t)controller->GetModeDirection(active) : 0;

    device->QueueModePage(page, false);
}

void GMK67Plugin::OnProfileAboutToLoad() {}
void GMK67Plugin::OnProfileLoad(nlohmann::json) {}
nlohmann::json GMK67Plugin::OnProfileSave() { return(nlohmann::json()); }
unsigned char* GMK67Plugin::OnSDKCommand(unsigned int, unsigned char*, unsigned int*) { return(nullptr); }
void GMK67Plugin::ProfileManagerUpdated(unsigned int) {}
void GMK67Plugin::ResourceManagerUpdated(unsigned int) {}
void GMK67Plugin::SettingsManagerUpdated(unsigned int) {}
