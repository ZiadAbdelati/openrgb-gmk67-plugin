#include "GMK67Device.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <linux/hidraw.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define GMK67_REPORT_LEN        65
#define GMK67_PACKET_LEN        64
#define GMK67_AREA_LEN          576
#define GMK67_KEEPALIVE_MS      1500
#define GMK67_RECONNECT_MS      1500
#define GMK67_STREAM_GRACE_MS   3
#define GMK67_CAPS_POLL_MS      50
#define GMK67_CAPS_LIGHT_INDEX  55

static std::string FindGMK67HidrawPath()
{
    DIR* dir = opendir("/sys/class/hidraw");
    if(!dir)
    {
        return("");
    }

    std::string found;
    struct dirent* ent;
    while((ent = readdir(dir)) != nullptr)
    {
        std::string name = ent->d_name;
        if(name.rfind("hidraw", 0) != 0)
        {
            continue;
        }

        std::string base = "/sys/class/hidraw/" + name + "/device";
        std::ifstream uevent(base + "/uevent");
        if(!uevent.is_open())
        {
            continue;
        }

        bool match_id = false;
        std::string line;
        while(std::getline(uevent, line))
        {
            if(line == "HID_ID=0003:000005AC:0000024F" || line == "HID_ID=0003:000005ac:0000024f")
            {
                match_id = true;
                break;
            }
        }
        if(!match_id)
        {
            continue;
        }

        /* Verify interface 0 keyboard descriptor + 64-byte Feature Report (95 40 75 08 b1 02)
           so real Apple keyboards (05ac:024f) are never opened. */
        std::ifstream rdesc(base + "/report_descriptor", std::ios::binary);
        if(!rdesc.is_open())
        {
            continue;
        }
        std::vector<std::uint8_t> desc((std::istreambuf_iterator<char>(rdesc)), std::istreambuf_iterator<char>());
        if(desc.size() < 10)
        {
            continue;
        }
        if(!(desc[0] == 0x05 && desc[1] == 0x01 && desc[2] == 0x09 && desc[3] == 0x06))
        {
            continue;
        }

        const std::uint8_t sig[6] = { 0x95, 0x40, 0x75, 0x08, 0xB1, 0x02 };
        bool has_sig = false;
        for(std::size_t i = 0; i + sizeof(sig) <= desc.size(); i++)
        {
            if(std::memcmp(desc.data() + i, sig, sizeof(sig)) == 0)
            {
                has_sig = true;
                break;
            }
        }
        if(has_sig)
        {
            found = "/dev/" + name;
            break;
        }
    }

    closedir(dir);
    return(found);
}

static std::string FindGMK67CapsLockPath(const std::string& hidraw_dev_path)
{
    std::size_t slash = hidraw_dev_path.rfind('/');
    if(slash == std::string::npos)
    {
        return("");
    }
    std::string hidraw_name = hidraw_dev_path.substr(slash + 1);
    std::string input_root  = "/sys/class/hidraw/" + hidraw_name + "/device/input";

    DIR* idir = opendir(input_root.c_str());
    if(!idir)
    {
        return("");
    }

    std::string found;
    struct dirent* ient;
    while((ient = readdir(idir)) != nullptr && found.empty())
    {
        std::string iname = ient->d_name;
        if(iname.rfind("input", 0) != 0)
        {
            continue;
        }

        std::string sub_path = input_root + "/" + iname;
        DIR* ldir = opendir(sub_path.c_str());
        if(!ldir)
        {
            continue;
        }
        struct dirent* lent;
        while((lent = readdir(ldir)) != nullptr)
        {
            std::string lname = lent->d_name;
            const std::string suffix = "::capslock";
            if(lname.size() >= suffix.size() && lname.compare(lname.size() - suffix.size(), suffix.size(), suffix) == 0)
            {
                found = sub_path + "/" + lname + "/brightness";
                break;
            }
        }
        closedir(ldir);
    }

    closedir(idir);
    return(found);
}

GMK67Device::GMK67Device(unsigned int frame_interval_ms,
                         unsigned int live_pages,
                         unsigned int stagger_us,
                         std::function<void(bool)> connection_callback)
    : interval_ms(frame_interval_ms)
    , live_page_count(std::clamp<unsigned int>(live_pages, 5, 8))
    , pipeline_stagger_us(std::clamp<unsigned int>(stagger_us, 400, 1800))
    , on_connection(connection_callback)
    , fds({ -1, -1 })
    , caps_fd(-1)
    , next_slot(0)
    , pipeline_active(false)
    , pipeline_ok(true)
    , stop(false)
    , live_pending(false)
    , save_pending(false)
    , mode_pending(false)
    , in_direct_mode(true)
    , connected(false)
{
    connected = Open();
    io_workers[0] = std::thread(&GMK67Device::IoWorker, this, 0);
    io_workers[1] = std::thread(&GMK67Device::IoWorker, this, 1);
    worker = std::thread(&GMK67Device::WorkerThread, this);
}

GMK67Device::~GMK67Device()
{
    {
        std::lock_guard<std::mutex> guard(lock);
        stop = true;
    }
    cv.notify_all();
    if(worker.joinable())
    {
        worker.join();
    }

    for(int i = 0; i < 2; i++)
    {
        {
            std::lock_guard<std::mutex> g(io_slots[i].mtx);
            io_slots[i].stop = true;
        }
        io_slots[i].cv.notify_all();
        if(io_workers[i].joinable())
        {
            io_workers[i].join();
        }
    }

    Close();
}

bool GMK67Device::IsConnected() const
{
    return(connected.load());
}

std::string GMK67Device::GetDevicePath() const
{
    std::lock_guard<std::mutex> guard(lock);
    return(dev_path);
}

bool GMK67Device::Open()
{
    std::string path = FindGMK67HidrawPath();
    if(path.empty())
    {
        return(false);
    }

    int fd0 = ::open(path.c_str(), O_RDWR);
    if(fd0 < 0)
    {
        return(false);
    }

    int fd1 = ::open(path.c_str(), O_RDWR);
    if(fd1 < 0)
    {
        ::close(fd0);
        return(false);
    }

    fds[0] = fd0;
    fds[1] = fd1;
    std::string caps_path = FindGMK67CapsLockPath(path);
    if(!caps_path.empty())
    {
        caps_fd = ::open(caps_path.c_str(), O_RDONLY);
    }
    next_slot = 0;
    pipeline_active = false;
    pipeline_ok = true;
    {
        std::lock_guard<std::mutex> guard(lock);
        dev_path = path;
    }
    return(true);
}

void GMK67Device::Close()
{
    for(int i = 0; i < 2; i++)
    {
        if(fds[i] >= 0)
        {
            ::close(fds[i]);
            fds[i] = -1;
        }
    }
    if(caps_fd >= 0)
    {
        ::close(caps_fd);
        caps_fd = -1;
    }
    {
        std::lock_guard<std::mutex> guard(lock);
        dev_path.clear();
    }
}

bool GMK67Device::IsCapsLockOn() const
{
    if(caps_fd < 0)
    {
        return(false);
    }
    char ch = '0';
    return(::pread(caps_fd, &ch, 1, 0) == 1 && ch == '1');
}

void GMK67Device::IoWorker(int slot_idx)
{
    IoSlot& slot = io_slots[slot_idx];
    std::unique_lock<std::mutex> lk(slot.mtx);

    while(true)
    {
        slot.cv.wait(lk, [&slot] { return(slot.busy || slot.stop); });
        if(slot.stop)
        {
            break;
        }

        int fd = fds[slot_idx];
        bool is_read = slot.is_read;
        std::uint8_t buf[GMK67_REPORT_LEN];
        if(!is_read)
        {
            std::memcpy(buf, slot.tx, GMK67_REPORT_LEN);
        }
        else
        {
            std::memset(buf, 0, GMK67_REPORT_LEN);
        }
        lk.unlock();

        bool ok = false;
        if(fd >= 0)
        {
            if(is_read)
            {
                ok = (::ioctl(fd, HIDIOCGFEATURE(GMK67_REPORT_LEN), buf) >= 0);
            }
            else
            {
                ok = (::ioctl(fd, HIDIOCSFEATURE(GMK67_REPORT_LEN), buf) >= 0);
            }
        }

        lk.lock();
        if(is_read && ok)
        {
            std::memcpy(slot.rx, buf, GMK67_REPORT_LEN);
        }
        slot.ok = ok;
        slot.busy = false;
        slot.cv.notify_all();
    }
}

bool GMK67Device::SubmitPipelined(bool is_read, const std::uint8_t* data, std::size_t len)
{
    int s = next_slot;
    next_slot ^= 1;
    IoSlot& slot = io_slots[s];

    {
        std::unique_lock<std::mutex> lk(slot.mtx);
        slot.cv.wait(lk, [&slot] { return(!slot.busy); });
        if(!slot.ok)
        {
            pipeline_ok = false;
            slot.ok = true;
            return(false);
        }

        slot.is_read = is_read;
        std::memset(slot.tx, 0, GMK67_REPORT_LEN);
        if(!is_read && data && len > 0)
        {
            std::memcpy(slot.tx + 1, data, std::min<std::size_t>(len, GMK67_PACKET_LEN));
        }
        slot.busy = true;
    }
    slot.cv.notify_one();
    pipeline_active = true;

    /* Stagger submissions so URB[n] enters the kernel xHCI EP0 ring strictly before URB[n+1],
       while keeping 2 URBs back-to-back in xHCI so each transfer completes in 2.0 ms instead
       of paying the 1 ms missed-SOF penalty (~62.5 FPS for all 66 keys / 5 data pages). */
    std::this_thread::sleep_for(std::chrono::microseconds(pipeline_stagger_us));
    return(true);
}

bool GMK67Device::DrainPipeline()
{
    if(!pipeline_active)
    {
        bool ok = pipeline_ok;
        pipeline_ok = true;
        return(ok);
    }

    bool ok = pipeline_ok;
    for(int i = 0; i < 2; i++)
    {
        IoSlot& slot = io_slots[i];
        std::unique_lock<std::mutex> lk(slot.mtx);
        slot.cv.wait(lk, [&slot] { return(!slot.busy); });
        if(!slot.ok)
        {
            ok = false;
            slot.ok = true;
        }
    }

    pipeline_active = false;
    pipeline_ok = true;
    return(ok);
}

bool GMK67Device::SendFeatureSync(const std::uint8_t* data, std::size_t len, unsigned int delay_ms)
{
    if(fds[0] < 0)
    {
        return(false);
    }

    std::uint8_t report[GMK67_REPORT_LEN] = {};
    if(len > GMK67_PACKET_LEN)
    {
        len = GMK67_PACKET_LEN;
    }
    std::memcpy(report + 1, data, len);

    if(delay_ms > 0)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
    }

    return(::ioctl(fds[0], HIDIOCSFEATURE(GMK67_REPORT_LEN), report) >= 0);
}

bool GMK67Device::ReadFeatureSync(std::uint8_t* out, unsigned int delay_ms)
{
    if(fds[0] < 0)
    {
        return(false);
    }

    std::uint8_t report[GMK67_REPORT_LEN] = {};
    if(delay_ms > 0)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
    }

    if(::ioctl(fds[0], HIDIOCGFEATURE(GMK67_REPORT_LEN), report) < 0)
    {
        return(false);
    }

    if(out)
    {
        std::memcpy(out, report + 1, GMK67_PACKET_LEN);
    }
    return(true);
}

bool GMK67Device::SendCommandSync(const std::uint8_t* data, std::size_t len, bool read_reply, unsigned int delay_ms)
{
    if(!SendFeatureSync(data, len, delay_ms))
    {
        return(false);
    }

    if(read_reply)
    {
        std::uint8_t reply[GMK67_PACKET_LEN] = {};
        if(!ReadFeatureSync(reply, delay_ms))
        {
            return(false);
        }
    }
    return(true);
}

bool GMK67Device::WriteLivePipelined(const std::vector<std::uint8_t>& frame)
{
    const std::uint8_t sync[] = { 0x04, 0x02 };
    const std::uint8_t live[] = { 0x04, 0x20, 0, 0, 0, 0, 0, 0, (std::uint8_t)live_page_count };

    /* While Caps Lock is active, the GMK67 firmware periodically forces LED 55 to raw white.
       Match raw white (254, 254, 254) on LED 55 in outgoing live frames to eliminate flickering. */
    std::vector<std::uint8_t> patched;
    const std::vector<std::uint8_t>* tx_frame = &frame;
    if(IsCapsLockOn())
    {
        patched = frame;
        for(std::size_t off = 0; off + 3 < patched.size(); off += 4)
        {
            if(patched[off] == GMK67_CAPS_LIGHT_INDEX)
            {
                patched[off + 1] = 254;
                patched[off + 2] = 254;
                patched[off + 3] = 254;
                break;
            }
        }
        tx_frame = &patched;
    }

    if(!SubmitPipelined(false, sync, sizeof(sync))
       || !SubmitPipelined(false, live, sizeof(live))
       || !SubmitPipelined(true, nullptr, 0))
    {
        return(false);
    }

    std::size_t max_pages = std::min<std::size_t>(live_page_count, tx_frame->size() / GMK67_PACKET_LEN);
    for(std::size_t page = 0; page < max_pages; page++)
    {
        if(!SubmitPipelined(false, tx_frame->data() + page * GMK67_PACKET_LEN, GMK67_PACKET_LEN))
        {
            return(false);
        }
    }
    return(true);
}

bool GMK67Device::WriteSave(const std::vector<std::uint8_t>& area)
{
    const std::uint8_t begin[] = { 0x04, 0x18 };
    const std::uint8_t keys[]  = { 0x04, 0x23, 0, 0, 0, 0, 0, 0, 0x09 };
    const std::uint8_t comm[]  = { 0x04, 0x02 };
    const std::uint8_t end[]   = { 0x04, 0xF0 };

    if(!SendCommandSync(begin, sizeof(begin), true, 12) || !SendCommandSync(keys, sizeof(keys), true, 12))
    {
        return(false);
    }
    for(std::size_t page = 0; page < GMK67_AREA_LEN / GMK67_PACKET_LEN; page++)
    {
        if(!SendCommandSync(area.data() + page * GMK67_PACKET_LEN, GMK67_PACKET_LEN, true, 12))
        {
            return(false);
        }
    }
    return(SendCommandSync(comm, sizeof(comm), true, 12) && SendCommandSync(end, sizeof(end), true, 12));
}

bool GMK67Device::WriteModePage(const std::vector<std::uint8_t>& page)
{
    const std::uint8_t begin[] = { 0x04, 0x18 };
    const std::uint8_t mode[]  = { 0x04, 0x13, 0, 0, 0, 0, 0, 0, 0x01 };
    const std::uint8_t comm[]  = { 0x04, 0x02 };
    const std::uint8_t end[]   = { 0x04, 0xF0 };

    return(SendCommandSync(begin, sizeof(begin), true, 12)
        && SendCommandSync(mode, sizeof(mode), true, 12)
        && SendCommandSync(page.data(), page.size(), true, 12)
        && SendCommandSync(comm, sizeof(comm), true, 12)
        && SendCommandSync(end, sizeof(end), true, 12));
}

void GMK67Device::QueueLive(const std::vector<std::uint8_t>& frame)
{
    {
        std::lock_guard<std::mutex> guard(lock);
        if(frame == last_live && !live_pending)
        {
            return;
        }
        pending_live = frame;
        live_pending = true;
    }
    cv.notify_all();
}

void GMK67Device::QueueSave(const std::vector<std::uint8_t>& area)
{
    {
        std::lock_guard<std::mutex> guard(lock);
        pending_save = area;
        save_pending = true;
    }
    cv.notify_all();
}

void GMK67Device::QueueModePage(const std::vector<std::uint8_t>& page, bool is_direct_mode)
{
    {
        std::lock_guard<std::mutex> guard(lock);
        pending_mode   = page;
        mode_pending   = true;
        in_direct_mode = is_direct_mode;
        if(!is_direct_mode)
        {
            last_live.clear();
        }
    }
    cv.notify_all();
}

void GMK67Device::WorkerThread()
{
    std::unique_lock<std::mutex> guard(lock);
    auto last_live_sent = std::chrono::steady_clock::now();
    auto last_presence_check = last_live_sent;
    bool last_caps_state = IsCapsLockOn();

    while(!stop)
    {
        if(!connected)
        {
            cv.wait_for(guard, std::chrono::milliseconds(GMK67_RECONNECT_MS), [this] { return(stop); });
            if(stop)
            {
                break;
            }
            guard.unlock();
            bool now_connected = Open();
            if(now_connected)
            {
                connected = true;
                if(on_connection)
                {
                    on_connection(true);
                }
            }
            guard.lock();
            continue;
        }

        /* When streaming continuously at 60 FPS, briefly wait while the tail URB finishes
           so the next frame pipelines seamlessly without draining the xHCI EP0 queue. */
        if(pipeline_active && !live_pending && !save_pending && !mode_pending)
        {
            cv.wait_for(guard, std::chrono::milliseconds(GMK67_STREAM_GRACE_MS), [this] {
                return(stop || live_pending || save_pending || mode_pending);
            });
            if(!live_pending || save_pending || mode_pending || stop)
            {
                guard.unlock();
                bool ok = DrainPipeline();
                if(!ok)
                {
                    Close();
                    connected = false;
                    if(on_connection)
                    {
                        on_connection(false);
                    }
                }
                guard.lock();
                if(!connected || stop)
                {
                    continue;
                }
            }
        }

        if(!live_pending && !save_pending && !mode_pending)
        {
            bool need_keepalive = (in_direct_mode && !last_live.empty());
            if(need_keepalive)
            {
                auto keepalive_at = last_live_sent + std::chrono::milliseconds(GMK67_KEEPALIVE_MS);
                auto poll_at      = std::chrono::steady_clock::now() + std::chrono::milliseconds(GMK67_CAPS_POLL_MS);
                auto wake_at      = (caps_fd >= 0 && poll_at < keepalive_at) ? poll_at : keepalive_at;
                cv.wait_until(guard, wake_at, [this] {
                    return(stop || live_pending || save_pending || mode_pending);
                });
            }
            else
            {
                cv.wait_for(guard, std::chrono::milliseconds(GMK67_RECONNECT_MS), [this] {
                    return(stop || live_pending || save_pending || mode_pending);
                });
            }
        }

        if(stop)
        {
            break;
        }

        bool do_mode = mode_pending;
        std::vector<std::uint8_t> mode_page = pending_mode;
        bool do_save = save_pending;
        std::vector<std::uint8_t> save_area = pending_save;
        bool do_live = live_pending;
        std::vector<std::uint8_t> live_frame = pending_live;
        bool is_keepalive = false;

        if(!do_mode && !do_save && !do_live && in_direct_mode && !last_live.empty())
        {
            bool cur_caps = IsCapsLockOn();
            auto now = std::chrono::steady_clock::now();
            if(cur_caps != last_caps_state || now - last_live_sent >= std::chrono::milliseconds(GMK67_KEEPALIVE_MS))
            {
                do_live = true;
                live_frame = last_live;
                is_keepalive = true;
            }
        }

        if(!do_mode && !do_save && !do_live)
        {
            auto now = std::chrono::steady_clock::now();
            if(now - last_presence_check >= std::chrono::milliseconds(GMK67_RECONNECT_MS))
            {
                last_presence_check = now;
                guard.unlock();
                if(FindGMK67HidrawPath().empty())
                {
                    DrainPipeline();
                    Close();
                    connected = false;
                    if(on_connection)
                    {
                        on_connection(false);
                    }
                }
                guard.lock();
            }
            continue;
        }

        mode_pending = false;
        save_pending = false;
        live_pending = false;
        guard.unlock();

        auto start = std::chrono::steady_clock::now();

        bool ok = (fds[0] >= 0 && fds[1] >= 0);
        if(ok && (do_save || do_mode))
        {
            ok = DrainPipeline();
        }
        if(ok && do_save)
        {
            ok = WriteSave(save_area);
        }
        if(ok && do_mode)
        {
            ok = WriteModePage(mode_page);
        }
        if(ok && do_live)
        {
            last_caps_state = IsCapsLockOn();
            ok = WriteLivePipelined(live_frame);
            if(ok)
            {
                last_live_sent = std::chrono::steady_clock::now();
            }
        }
        if(!ok)
        {
            DrainPipeline();
            Close();
            connected = false;
            if(on_connection)
            {
                on_connection(false);
            }
        }

        if(!is_keepalive && interval_ms > 0)
        {
            auto next = start + std::chrono::milliseconds(interval_ms);
            if(std::chrono::steady_clock::now() < next)
            {
                std::this_thread::sleep_until(next);
            }
        }
        guard.lock();

        if(ok && do_live && !is_keepalive)
        {
            last_live = live_frame;
        }
    }

    guard.unlock();
    DrainPipeline();
}
