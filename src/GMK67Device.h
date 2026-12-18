#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

/*---------------------------------------------------------*\
| Zuoya GMK67 (05AC:024F, hfd.cn) lighting on stock FW.     |
| Linux hidraw interface 0, 64-byte Feature Report (no ID). |
|   Live frames:  04 02, 04 20 + N pages (volatile RAM)     |
|                 2-fd ping-pong EP0 pipeline (~62.5 FPS)   |
|   Saved layout: 04 18, 04 23 + 9 pages, 04 02, 04 f0      |
|   Effect page:  04 18, 04 13 + 1 page,  04 02, 04 f0      |
\*---------------------------------------------------------*/
class GMK67Device
{
public:
    GMK67Device(unsigned int frame_interval_ms,
                unsigned int live_pages,
                unsigned int stagger_us,
                std::function<void(bool)> connection_callback);
    ~GMK67Device();

    void            QueueLive(const std::vector<std::uint8_t>& frame);
    void            QueueSave(const std::vector<std::uint8_t>& area);
    void            QueueModePage(const std::vector<std::uint8_t>& page, bool is_direct_mode);
    bool            IsConnected() const;
    std::string     GetDevicePath() const;

private:
    struct IoSlot
    {
        std::mutex              mtx;
        std::condition_variable cv;
        bool                    busy    = false;
        bool                    stop    = false;
        bool                    is_read = false;
        bool                    ok      = true;
        std::uint8_t            tx[65]  = {};
        std::uint8_t            rx[65]  = {};
    };

    bool            Open();
    void            Close();
    bool            IsCapsLockOn() const;
    void            IoWorker(int slot_idx);
    bool            SubmitPipelined(bool is_read, const std::uint8_t* data, std::size_t len);
    bool            DrainPipeline();

    bool            SendFeatureSync(const std::uint8_t* data, std::size_t len, unsigned int delay_ms);
    bool            ReadFeatureSync(std::uint8_t* out, unsigned int delay_ms);
    bool            SendCommandSync(const std::uint8_t* data, std::size_t len, bool read_reply, unsigned int delay_ms);

    bool            WriteLivePipelined(const std::vector<std::uint8_t>& frame);
    bool            WriteSave(const std::vector<std::uint8_t>& area);
    bool            WriteModePage(const std::vector<std::uint8_t>& page);
    void            WorkerThread();

    unsigned int                interval_ms;
    unsigned int                live_page_count;
    unsigned int                pipeline_stagger_us;
    std::function<void(bool)>   on_connection;

    std::array<int, 2>          fds;
    int                         caps_fd;
    std::array<IoSlot, 2>       io_slots;
    std::array<std::thread, 2>  io_workers;
    int                         next_slot;
    bool                        pipeline_active;
    bool                        pipeline_ok;

    std::string                 dev_path;
    std::thread                 worker;
    mutable std::mutex          lock;
    std::condition_variable     cv;
    bool                        stop;
    bool                        live_pending;
    bool                        save_pending;
    bool                        mode_pending;
    bool                        in_direct_mode;
    std::vector<std::uint8_t>   pending_live;
    std::vector<std::uint8_t>   last_live;
    std::vector<std::uint8_t>   pending_save;
    std::vector<std::uint8_t>   pending_mode;
    std::atomic<bool>           connected;
};
