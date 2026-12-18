#pragma once

#include <QObject>
#include <QLabel>
#include <QPointer>
#include <array>
#include <atomic>
#include <mutex>
#include "OpenRGBPluginInterface.h"
#include "GMK67Device.h"

struct ColorCalibration
{
    double  gamma  = 2.0;
    double  gain_r = 1.00;
    double  gain_g = 0.95;
    double  gain_b = 0.38;
};

class GMK67Plugin : public QObject, public OpenRGBPluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID OpenRGBPluginInterface_IID FILE "GMK67Plugin.json")
    Q_INTERFACES(OpenRGBPluginInterface)

public:
    ~GMK67Plugin() override;

    OpenRGBPluginInfo   GetPluginInfo() override;
    unsigned int        GetPluginAPIVersion() override;

    void                Load(OpenRGBPluginAPIInterface* plugin_api_ptr) override;
    QWidget*            GetWidget() override;
    QMenu*              GetTrayMenu() override;
    void                Unload() override;
    void                OnProfileAboutToLoad() override;
    void                OnProfileLoad(nlohmann::json profile_data) override;
    nlohmann::json      OnProfileSave() override;
    unsigned char*      OnSDKCommand(unsigned int pkt_id, unsigned char* pkt_data, unsigned int* pkt_size) override;

    void                ProfileManagerUpdated(unsigned int update_reason) override;
    void                ResourceManagerUpdated(unsigned int update_reason) override;
    void                SettingsManagerUpdated(unsigned int update_reason) override;

    void                UpdateLEDs();
    void                UpdateMode();
    void                SaveMode();

private:
    nlohmann::json              LoadSettings();
    void                        SaveSettings();
    void                        RebuildLUT();
    std::vector<std::uint8_t>   BuildSaveArea();
    void                        OnConnectionChanged(bool connected);
    void                        ApplyCalibration(double gamma, double r, double g, double b);

    OpenRGBPluginAPIInterface*  api                 = nullptr;
    RGBControllerInterface*     controller          = nullptr;
    GMK67Device*                device              = nullptr;
    QPointer<QLabel>            status_label;
    std::vector<std::uint8_t>   light_indices;
    unsigned int                frame_interval_ms   = 0;
    unsigned int                live_pages          = 5;
    unsigned int                pipeline_stagger_us = 1100;
    std::atomic<int>            applied_mode        = -1;

    std::mutex                      cal_mutex;
    ColorCalibration                calibration;
    std::array<std::uint8_t, 256>   lut_r{};
    std::array<std::uint8_t, 256>   lut_g{};
    std::array<std::uint8_t, 256>   lut_b{};
};
