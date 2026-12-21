/*---------------------------------------------------------*\
| MchoseG75Controller.cpp                                   |
|                                                           |
|   Driver for MCHOSE G75 / G75 Pro Mechanical Keyboard     |
|   Supports both Wired (0x258A:0x010C) and 2.4G (0x41E4:0x2001)|
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <algorithm>
#include <cstring>
#include "MchoseG75Controller.h"
#include "StringUtils.h"

namespace
{
constexpr unsigned char MCHOSE_G75_REPORT_ID       = 0x06;
constexpr unsigned char MCHOSE_G75_WRITE_CONFIG    = 0x04;
constexpr unsigned char MCHOSE_G75_READ_CONFIG     = 0x84;
constexpr unsigned char MCHOSE_G75_STREAM_FRAME    = 0x08;
constexpr unsigned char MCHOSE_G75_CUSTOM_MODE     = 21;
constexpr unsigned char MCHOSE_G75_WIRELESS_REPORT_ID = 0x13;
constexpr size_t        MCHOSE_G75_CONFIG_SIZE     = 128;
constexpr size_t        MCHOSE_G75_PERKEY_SIZE     = MCHOSE_G75_LEDS_COUNT * 3;
constexpr size_t        MCHOSE_G75_WIRELESS_REPORT_SIZE = 20;
constexpr unsigned char MCHOSE_G75_CONFIG_MAGIC[]  = { 0x5A, 0xA5 };

void BuildWiredFeatureReport(unsigned char* report,
                             unsigned char command,
                             unsigned short length,
                             const unsigned char* payload)
{
    memset(report, 0, MCHOSE_G75_WIRED_BUF_SIZE);
    report[0] = MCHOSE_G75_REPORT_ID;
    report[1] = command;
    report[4] = 0x01;
    report[6] = static_cast<unsigned char>(length & 0xFF);
    report[7] = static_cast<unsigned char>((length >> 8) & 0xFF);

    if(payload && length > 0)
    {
        memcpy(&report[8], payload, length);
    }
}
}

MchoseG75Controller::MchoseG75Controller(hid_device* dev_handle, const char* path, int connection_mode)
{
    dev                 = dev_handle;
    location            = path ? path : "";
    mode                = connection_mode;
    stop_thread         = false;
    has_pending_update  = false;
    last_reconnect_time = std::chrono::steady_clock::time_point::min();

    worker_thread       = std::thread(&MchoseG75Controller::WorkerThreadLoop, this);
}

MchoseG75Controller::~MchoseG75Controller()
{
    stop_thread = true;
    update_cv.notify_all();

    if(worker_thread.joinable())
    {
        worker_thread.join();
    }

    std::lock_guard<std::mutex> lock(dev_mutex);
    if(dev)
    {
        hid_close(dev);
        dev = nullptr;
    }
}

bool MchoseG75Controller::IsMatchingInterface(const hid_device_info* info, int mode)
{
    if(!info || info->interface_number != 1)
    {
        return false;
    }

    std::string dev_path = info->path ? info->path : "";

#ifdef _WIN32
    if(mode == MCHOSE_G75_MODE_WIRED)
    {
        return (info->usage_page == 0xFF00 ||
                dev_path.find("col06") != std::string::npos ||
                dev_path.find("Col06") != std::string::npos);
    }
    if(mode == MCHOSE_G75_MODE_WIRELESS)
    {
        return (info->usage_page == 0xFF02 ||
                dev_path.find("col01") != std::string::npos ||
                dev_path.find("Col01") != std::string::npos);
    }
#else
#if defined(__linux__)
    if(mode == MCHOSE_G75_MODE_WIRED)
    {
        return info->usage_page == 0xFF00;
    }
    if(mode == MCHOSE_G75_MODE_WIRELESS)
    {
        return info->usage_page == 0xFF02 || info->usage_page == 0xFF04;
    }
#endif
    if(mode == MCHOSE_G75_MODE_WIRED)
    {
        return (info->usage_page == 0 || info->usage_page == 0xFF00);
    }
    if(mode == MCHOSE_G75_MODE_WIRELESS)
    {
        return (info->usage_page == 0 || info->usage_page == 0xFF02);
    }
#endif

    return false;
}

std::vector<RGBColor> MchoseG75Controller::ScaleBrightness(const std::vector<RGBColor>& colors, unsigned int brightness)
{
    if(brightness >= 100)
    {
        return colors;
    }

    std::vector<RGBColor> scaled(colors.size());
    for(size_t i = 0; i < colors.size(); ++i)
    {
        unsigned char r = static_cast<unsigned char>((RGBGetRValue(colors[i]) * brightness) / 100);
        unsigned char g = static_cast<unsigned char>((RGBGetGValue(colors[i]) * brightness) / 100);
        unsigned char b = static_cast<unsigned char>((RGBGetBValue(colors[i]) * brightness) / 100);
        scaled[i] = ToRGBColor(r, g, b);
    }
    return scaled;
}

void MchoseG75Controller::PackPlanarRGB(const std::vector<RGBColor>& colors, unsigned char* dst)
{
    size_t count = std::min(colors.size(), MCHOSE_G75_LEDS_COUNT);
    for(size_t i = 0; i < count; ++i)
    {
        dst[i]                             = RGBGetRValue(colors[i]);
        dst[MCHOSE_G75_LEDS_COUNT + i]     = RGBGetGValue(colors[i]);
        dst[2 * MCHOSE_G75_LEDS_COUNT + i] = RGBGetBValue(colors[i]);
    }
}

void MchoseG75Controller::PackInterleavedRGB(const std::vector<RGBColor>& colors, unsigned char* dst)
{
    size_t count = std::min(colors.size(), MCHOSE_G75_LEDS_COUNT);
    for(size_t i = 0; i < count; ++i)
    {
        dst[3 * i]     = RGBGetRValue(colors[i]);
        dst[3 * i + 1] = RGBGetGValue(colors[i]);
        dst[3 * i + 2] = RGBGetBValue(colors[i]);
    }
}

void MchoseG75Controller::Reconnect()
{
    std::lock_guard<std::mutex> lock(dev_mutex);
    ReconnectLocked();
}

void MchoseG75Controller::ReconnectLocked()
{
    // Rate-limit reconnections to avoid hammering USB bus on disconnected devices
    auto now = std::chrono::steady_clock::now();
    if(std::chrono::duration_cast<std::chrono::milliseconds>(now - last_reconnect_time).count() < 2000)
    {
        return;
    }
    last_reconnect_time = now;

    if(dev)
    {
        hid_close(dev);
        dev = nullptr;
        if(mode == MCHOSE_G75_MODE_WIRED)
        {
            wired_custom_mode_initialized = false;
            wired_mode_initialization_attempted = false;
        }
    }

    // Attempt direct reopen of known device path first
    if(!location.empty())
    {
        hid_device* quick_dev = hid_open_path(location.c_str());
        if(quick_dev)
        {
            dev = quick_dev;
            if(mode == MCHOSE_G75_MODE_WIRED)
            {
                wired_custom_mode_initialized = false;
                wired_mode_initialization_attempted = false;
            }
            return;
        }
    }

    uint16_t vid = (mode == MCHOSE_G75_MODE_WIRED) ? MCHOSE_G75_WIRED_VID : MCHOSE_G75_WIRELESS_VID;
    uint16_t pid = (mode == MCHOSE_G75_MODE_WIRED) ? MCHOSE_G75_WIRED_PID : MCHOSE_G75_WIRELESS_PID;

    struct hid_device_info* devs    = hid_enumerate(vid, pid);
    struct hid_device_info* cur_dev = devs;

    while(cur_dev)
    {
        if(IsMatchingInterface(cur_dev, mode) && cur_dev->path)
        {
            hid_device* new_dev = hid_open_path(cur_dev->path);
            if(new_dev)
            {
                dev      = new_dev;
                location = cur_dev->path;
                if(mode == MCHOSE_G75_MODE_WIRED)
                {
                    wired_custom_mode_initialized = false;
                    wired_mode_initialization_attempted = false;
                }
                break;
            }
        }
        cur_dev = cur_dev->next;
    }
    hid_free_enumeration(devs);
}

std::string MchoseG75Controller::GetLocation()
{
    std::lock_guard<std::mutex> lock(dev_mutex);
    return ("HID: " + location);
}

std::string MchoseG75Controller::GetName() const
{
    return (mode == MCHOSE_G75_MODE_WIRED) ? "MCHOSE G75 (Wired)" : "MCHOSE G75 (Wireless 2.4G)";
}

int MchoseG75Controller::GetConnectionMode() const
{
    return mode;
}

std::string MchoseG75Controller::GetSerialString()
{
    std::lock_guard<std::mutex> lock(dev_mutex);
    if(!dev)
    {
        return "";
    }
    wchar_t serial_string[128];
    int ret = hid_get_serial_number_string(dev, serial_string, 128);
    if(ret != 0)
    {
        return "";
    }
    return StringUtils::wstring_to_string(serial_string);
}

void MchoseG75Controller::SetLEDsDirect(const std::vector<RGBColor>& colors)
{
    {
        std::lock_guard<std::mutex> lock(update_mutex);
        pending_colors     = colors;
        has_pending_update = true;
    }
    update_cv.notify_one();
}

void MchoseG75Controller::WorkerThreadLoop()
{
    // The wired streaming path is safe at the measured 46ms frame interval.
    // Keep the receiver's conservative frame interval while its link-specific
    // throughput has not been measured for this VID/PID.
    const auto min_interval = (mode == MCHOSE_G75_MODE_WIRED)
        ? std::chrono::milliseconds(46)
        : std::chrono::milliseconds(150);

    auto last_send_time = std::chrono::steady_clock::now() - min_interval;

    if(mode == MCHOSE_G75_MODE_WIRED)
    {
        std::lock_guard<std::mutex> lock(dev_mutex);
        if(!dev)
        {
            ReconnectLocked();
        }
        if(dev)
        {
            EnsureWiredCustomModeLocked();
        }
    }

    while(!stop_thread)
    {
        std::vector<RGBColor> colors_to_send;
        {
            std::unique_lock<std::mutex> lock(update_mutex);
            update_cv.wait(lock, [this]() {
                return stop_thread.load() || has_pending_update;
            });

            if(stop_thread)
            {
                break;
            }

            auto now     = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_send_time);
            if(elapsed < min_interval)
            {
                auto wait_time = min_interval - elapsed;
                update_cv.wait_for(lock, wait_time, [this]() {
                    return stop_thread.load();
                });
                if(stop_thread)
                {
                    break;
                }
            }

            colors_to_send     = std::move(pending_colors);
            has_pending_update = false;
        }

        if(!colors_to_send.empty() && !stop_thread)
        {
            bool frame_ready = true;
            if(mode == MCHOSE_G75_MODE_WIRED)
            {
                std::lock_guard<std::mutex> lock(dev_mutex);
                if(!dev)
                {
                    ReconnectLocked();
                }
                if(dev && !wired_custom_mode_initialized)
                {
                    EnsureWiredCustomModeLocked();
                }
                frame_ready = dev && wired_custom_mode_initialized;
            }

            if(frame_ready)
            {
                SendFrame(colors_to_send);
                last_send_time = std::chrono::steady_clock::now();
            }
        }
    }
}

void MchoseG75Controller::SendFrame(const std::vector<RGBColor>& colors)
{
    if(mode == MCHOSE_G75_MODE_WIRED)
    {
        SetLEDsDirectWired(colors);
    }
    else
    {
        SetLEDsDirectWireless(colors);
    }
}

void MchoseG75Controller::SetLEDsDirectWired(const std::vector<RGBColor>& colors)
{
    unsigned char rgb[MCHOSE_G75_PERKEY_SIZE] = {};
    PackInterleavedRGB(colors, rgb);

    std::lock_guard<std::mutex> lock(dev_mutex);
    if(!dev || !wired_custom_mode_initialized)
    {
        return;
    }

    if(SendWiredFeatureReportLocked(MCHOSE_G75_STREAM_FRAME,
                                    static_cast<unsigned short>(MCHOSE_G75_PERKEY_SIZE),
                                    rgb))
    {
        return;
    }

    wired_custom_mode_initialized = false;
    ReconnectLocked();
}

bool MchoseG75Controller::ReadWiredConfigLocked(unsigned char* config)
{
    if(!dev || !config)
    {
        return false;
    }

    unsigned char request[MCHOSE_G75_WIRED_BUF_SIZE];
    unsigned char response[MCHOSE_G75_WIRED_BUF_SIZE] = {};
    BuildWiredFeatureReport(request,
                            MCHOSE_G75_READ_CONFIG,
                            static_cast<unsigned short>(MCHOSE_G75_CONFIG_SIZE),
                            nullptr);

    if(hid_send_feature_report(dev, request, sizeof(request)) != static_cast<int>(sizeof(request)))
    {
        return false;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    response[0] = MCHOSE_G75_REPORT_ID;
    int received = hid_get_feature_report(dev, response, sizeof(response));
    if(received < static_cast<int>(8 + MCHOSE_G75_CONFIG_SIZE) ||
       memcmp(response, request, 8) != 0)
    {
        return false;
    }

    memcpy(config, &response[8], MCHOSE_G75_CONFIG_SIZE);
    return true;
}

bool MchoseG75Controller::SendWiredFeatureReportLocked(unsigned char command,
                                                       unsigned short length,
                                                       const unsigned char* payload)
{
    if(!dev || length > MCHOSE_G75_WIRED_BUF_SIZE - 8)
    {
        return false;
    }

    unsigned char report[MCHOSE_G75_WIRED_BUF_SIZE];
    BuildWiredFeatureReport(report, command, length, payload);
    return hid_send_feature_report(dev, report, sizeof(report)) == static_cast<int>(sizeof(report));
}

bool MchoseG75Controller::EnsureWiredCustomModeLocked()
{
    if(wired_custom_mode_initialized)
    {
        return true;
    }
    if(wired_mode_initialization_attempted)
    {
        return false;
    }
    wired_mode_initialization_attempted = true;

    unsigned char config[MCHOSE_G75_CONFIG_SIZE];
    if(!ReadWiredConfigLocked(config) ||
       memcmp(&config[126], MCHOSE_G75_CONFIG_MAGIC, sizeof(MCHOSE_G75_CONFIG_MAGIC)) != 0)
    {
        return false;
    }

    if(config[9] != 1 || config[10] != MCHOSE_G75_CUSTOM_MODE || config[11] != 0x20)
    {
        config[9]  = 1;
        config[10] = MCHOSE_G75_CUSTOM_MODE;
        config[11] = 0x20;

        if(!SendWiredFeatureReportLocked(MCHOSE_G75_WRITE_CONFIG,
                                         static_cast<unsigned short>(MCHOSE_G75_CONFIG_SIZE),
                                         config))
        {
            return false;
        }

        // Config writes trigger an asynchronous firmware repaint. Keep this
        // one-time connection setup outside the frame stream and let it settle.
        std::this_thread::sleep_for(std::chrono::milliseconds(400));

        unsigned char verify[MCHOSE_G75_CONFIG_SIZE];
        if(!ReadWiredConfigLocked(verify) ||
           memcmp(config, verify, MCHOSE_G75_CONFIG_SIZE) != 0)
        {
            return false;
        }
    }

    wired_custom_mode_initialized = true;
    return true;
}

void MchoseG75Controller::SetLEDsDirectWireless(const std::vector<RGBColor>& colors)
{
    // Build 378-byte planar buffer (126 R + 126 G + 126 B)
    unsigned char raw_buffer[MCHOSE_G75_LEDS_COUNT * 3];
    memset(raw_buffer, 0x00, sizeof(raw_buffer));
    PackPlanarRGB(colors, raw_buffer);

    std::lock_guard<std::mutex> lock(dev_mutex);
    if(!dev)
    {
        ReconnectLocked();
        if(!dev)
        {
            return;
        }
    }

    // Send 27 chunks of 14 bytes via 20-byte Output Reports (Report ID 0x13)
    unsigned char packet[MCHOSE_G75_WIRELESS_REPORT_SIZE];
    for(int chunk_idx = 0; chunk_idx < MCHOSE_G75_WIRELESS_CHUNKS; ++chunk_idx)
    {
        if(stop_thread)
        {
            break;
        }

        packet[0] = MCHOSE_G75_WIRELESS_REPORT_ID;
        packet[1] = 0x02;
        packet[2] = 0x1B;
        packet[3] = static_cast<unsigned char>(chunk_idx);
        packet[4] = static_cast<unsigned char>(MCHOSE_G75_CHUNK_SIZE);

        memcpy(&packet[5], &raw_buffer[static_cast<size_t>(chunk_idx) * MCHOSE_G75_CHUNK_SIZE], MCHOSE_G75_CHUNK_SIZE);

        unsigned int checksum = 0;
        for(int b = 0; b < 19; ++b)
        {
            checksum += packet[b];
        }
        packet[19] = static_cast<unsigned char>(checksum & 0xFF);

        int written = hid_write(dev, packet, sizeof(packet));
        if(written != static_cast<int>(sizeof(packet)))
        {
            ReconnectLocked();
            break;
        }
        if(chunk_idx + 1 < MCHOSE_G75_WIRELESS_CHUNKS)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}
