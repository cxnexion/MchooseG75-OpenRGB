/*---------------------------------------------------------*\
| MchoseG75Controller.h                                     |
|                                                           |
|   Driver for MCHOSE G75 / G75 Pro Mechanical Keyboard     |
|   Supports both Wired (0x258A:0x010C) and 2.4G (0x41E4:0x2001)|
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <chrono>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include "RGBController.h"

#if defined(__has_include)
  #if __has_include(<hidapi/hidapi.h>)
    #include <hidapi/hidapi.h>
  #elif __has_include(<hidapi.h>)
    #include <hidapi.h>
  #else
    #include "hidapi.h"
  #endif
#else
  #include <hidapi/hidapi.h>
#endif

enum
{
    MCHOSE_G75_MODE_WIRED    = 0,
    MCHOSE_G75_MODE_WIRELESS = 1
};

inline constexpr uint16_t MCHOSE_G75_WIRED_VID        = 0x258A;
inline constexpr uint16_t MCHOSE_G75_WIRED_PID        = 0x010C;

inline constexpr uint16_t MCHOSE_G75_WIRELESS_VID     = 0x41E4;
inline constexpr uint16_t MCHOSE_G75_WIRELESS_PID     = 0x2001;

inline constexpr size_t   MCHOSE_G75_LEDS_COUNT       = 126;
inline constexpr size_t   MCHOSE_G75_WIRED_BUF_SIZE   = 520;
inline constexpr int      MCHOSE_G75_WIRELESS_CHUNKS  = 27;
inline constexpr size_t   MCHOSE_G75_CHUNK_SIZE       = 14;

class MchoseG75Controller
{
public:
    MchoseG75Controller(hid_device* dev_handle, const char* path, int connection_mode);
    ~MchoseG75Controller();

    std::string GetLocation();
    std::string GetName() const;
    std::string GetSerialString();
    int         GetConnectionMode() const;

    void        SetLEDsDirect(const std::vector<RGBColor>& colors);
    void        Reconnect();

    static bool IsMatchingInterface(const hid_device_info* info, int mode);
    static std::vector<RGBColor> ScaleBrightness(const std::vector<RGBColor>& colors, unsigned int brightness);

private:
    hid_device* dev;
    std::string location;
    int         mode;

    std::mutex                            dev_mutex;
    std::chrono::steady_clock::time_point last_reconnect_time;
    bool                                  wired_custom_mode_initialized = false;
    bool                                  wired_mode_initialization_attempted = false;

    std::mutex                            update_mutex;
    std::condition_variable               update_cv;
    std::thread                           worker_thread;
    std::atomic<bool>                     stop_thread;
    bool                                  has_pending_update;
    std::vector<RGBColor>                 pending_colors;

    void        ReconnectLocked();
    bool        EnsureWiredCustomModeLocked();
    bool        ReadWiredConfigLocked(unsigned char* config);
    bool        SendWiredFeatureReportLocked(unsigned char command, unsigned short length, const unsigned char* payload);
    void        WorkerThreadLoop();
    void        SendFrame(const std::vector<RGBColor>& colors);
    void        SetLEDsDirectWired(const std::vector<RGBColor>& colors);
    void        SetLEDsDirectWireless(const std::vector<RGBColor>& colors);
    static void PackPlanarRGB(const std::vector<RGBColor>& colors, unsigned char* dst);
    static void PackInterleavedRGB(const std::vector<RGBColor>& colors, unsigned char* dst);
};
