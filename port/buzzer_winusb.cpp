#include "buzzer_winusb.h"
#include "buzzer_hid.h"
#include "buzzer_led.h"
#include "buzzer_input.h"
#include "buzzer_protocol.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cfgmgr32.h>
#include <objbase.h>
#include <winusb.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <process.h>
#include <cwchar>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace buzz_winusb {
namespace {
constexpr GUID usb_device_interface = {0xa5dcbf10,0x6530,0x11d2,{0x90,0x1f,0x00,0xc0,0x4f,0xb9,0x51,0xed}};
constexpr DWORD scan_interval = 1000;

HANDLE stop_event = nullptr;
HANDLE worker = nullptr;
ClaimSlot claim_receiver_slot = nullptr;
ReleaseSlot release_receiver_slot = nullptr;

void append_paths(GUID guid, wchar_t* instance, std::vector<std::wstring>& paths)
{
    constexpr auto flags = CM_GET_DEVICE_INTERFACE_LIST_PRESENT;
    ULONG count = 0;
    if (CM_Get_Device_Interface_List_SizeW(&count,&guid,instance,flags) != CR_SUCCESS ||
        count < 2 || count > 32768) return;
    std::vector<wchar_t> list(count);
    if (CM_Get_Device_Interface_ListW(&guid,instance,list.data(),count,flags) != CR_SUCCESS) return;
    for (const wchar_t* path = list.data(); *path; path += std::wcslen(path)+1) {
        paths.emplace_back(path);
    }
}

const buzz_hid::ReceiverId* receiver_id(std::wstring_view instance)
{
    wchar_t prefix[std::size(L"USB\\VID_0000&PID_0000")];
    constexpr auto length = std::size(prefix)-1;
    if (instance.size() <= length || (instance[length] != L'&' && instance[length] != L'\\')) return nullptr;

    for (const auto& id : buzz_hid::receiver_ids) {
        std::swprintf(prefix,std::size(prefix),L"USB\\VID_%04X&PID_%04X",
                      unsigned(id.vendor),unsigned(id.product));
        if (_wcsnicmp(instance.data(),prefix,length) == 0) return &id;
    }
    return nullptr;
}

struct Candidate {
    std::wstring instance;
    buzz_hid::ReceiverId id;
    std::vector<std::wstring> paths;
};

std::vector<Candidate> discover()
{
    constexpr auto flags = CM_GETIDLIST_FILTER_SERVICE | CM_GETIDLIST_FILTER_PRESENT |
                           CM_GETIDLIST_DONOTGENERATE;
    ULONG count = 0;
    if (CM_Get_Device_ID_List_SizeW(&count,L"WinUSB",flags) != CR_SUCCESS ||
        count < 2 || count > 65536) return {};
    std::vector<wchar_t> list(count);
    if (CM_Get_Device_ID_ListW(L"WinUSB",list.data(),count,flags) != CR_SUCCESS) return {};

    std::vector<Candidate> candidates;
    for (auto* id = list.data(); *id; id += std::wcslen(id)+1) {
        const auto* matched = receiver_id(id);
        if (!matched) continue;

        Candidate candidate{id,*matched,{}};
        DEVINST node;
        HKEY key;
        if (CM_Locate_DevNodeW(&node,id,CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
            CM_Open_DevNode_Key(node,KEY_QUERY_VALUE,0,RegDisposition_OpenExisting,&key,
                                CM_REGISTRY_HARDWARE) == CR_SUCCESS) {
            // Zadig writes this on the device. Enumerate the live links through PnP.
            for (const auto* name : {L"DeviceInterfaceGUIDs", L"DeviceInterfaceGUID"}) {
                std::array<wchar_t,2048> values{};
                DWORD bytes = sizeof(values);
                if (RegGetValueW(key,nullptr,name,RRF_RT_REG_MULTI_SZ | RRF_RT_REG_SZ,
                                 nullptr,values.data(),&bytes) != ERROR_SUCCESS) continue;
                for (auto* entry = values.data(); *entry; entry += std::wcslen(entry)+1) {
                    GUID guid;
                    if (CLSIDFromString(entry,&guid) == S_OK) append_paths(guid,id,candidate.paths);
                }
            }
            RegCloseKey(key);
        }
        append_paths(usb_device_interface,id,candidate.paths);
        std::sort(candidate.paths.begin(),candidate.paths.end());
        candidate.paths.erase(std::unique(candidate.paths.begin(),candidate.paths.end()),candidate.paths.end());
        candidates.push_back(std::move(candidate));
    }
    std::sort(candidates.begin(),candidates.end(),[](const auto& a, const auto& b) {
        return a.instance < b.instance;
    });
    return candidates;
}

class Receiver {
public:
    Receiver(const std::wstring& instance_id, buzz_hid::ReceiverId id)
        : instance(instance_id), id_(id) {}

    ~Receiver()
    {
        if (connected_) {
            fprintf(stderr,"[buzz-winusb] receiver %d disconnected\n",slot_+1);
        }
        close();
        if (slot_ >= 0) release_receiver_slot(static_cast<unsigned>(slot_));
    }

    int claim_slot()
    {
        slot_ = claim_receiver_slot(instance);
        return slot_;
    }

    bool open(const std::vector<std::wstring>& paths)
    {
        for (const auto& path : paths) {
            file_ = CreateFileW(path.c_str(),GENERIC_READ | GENERIC_WRITE,FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
            if (file_ != INVALID_HANDLE_VALUE && open_interface()) return true;
            close();
        }
        return false;
    }

    bool begin_read()
    {
        reset_operation();
        pending_ = submitted(WinUsb_ReadPipe(usb_,pipe_in_,input_.data(),packet_size_,nullptr,&io_));
        return pending_;
    }

    bool finish_read()
    {
        ULONG bytes = 0;
        pending_ = false;
        if (!WinUsb_GetOverlappedResult(usb_,&io_,&bytes,FALSE)) return false;
        uint32_t buttons;
        if (bytes > packet_size_ || !buzz_usb::decode_report(input_.data(),bytes,buttons)) {
            if (!require_neutral_) {
                fprintf(stderr,"[buzz-winusb] invalid input report (%lu bytes)\n",bytes);
                require_neutral_ = true;
                buzz_input_physical_state(static_cast<unsigned>(slot_),0,false);
            }
        } else if (!require_neutral_ || buttons == 0) {
            if (!connected_) fprintf(stderr,"[buzz-winusb] receiver %d first report: %lu bytes\n",slot_+1,bytes);
            require_neutral_ = false;
            connected_ = true;
            buzz_input_physical_state(static_cast<unsigned>(slot_),buttons,true);
        }
        return begin_read();
    }

    HANDLE event() const { return io_.hEvent; }
    const std::wstring instance;

private:
    bool open_interface()
    {
        if (!WinUsb_Initialize(file_,&usb_)) return false;
        USB_DEVICE_DESCRIPTOR device{};
        ULONG bytes = 0;
        if (!WinUsb_GetDescriptor(usb_,USB_DEVICE_DESCRIPTOR_TYPE,0,0,
                                  reinterpret_cast<PUCHAR>(&device),sizeof(device),&bytes) ||
            bytes != sizeof(device) || device.idVendor != id_.vendor || device.idProduct != id_.product) return false;

        USB_INTERFACE_DESCRIPTOR usb_interface{};
        if (!WinUsb_QueryInterfaceSettings(usb_,0,&usb_interface)) return false;
        pipe_in_ = 0;
        UCHAR pipe_out = 0;
        for (UCHAR index = 0; index < usb_interface.bNumEndpoints; ++index) {
            WINUSB_PIPE_INFORMATION pipe{};
            if (!WinUsb_QueryPipe(usb_,0,index,&pipe) || pipe.PipeType != UsbdPipeTypeInterrupt) continue;
            if (USB_ENDPOINT_DIRECTION_IN(pipe.PipeId)) {
                if (!pipe_in_ && pipe.MaximumPacketSize >= buzz_usb::input_report_size &&
                    pipe.MaximumPacketSize <= input_.size()) {
                    pipe_in_ = pipe.PipeId;
                    packet_size_ = pipe.MaximumPacketSize;
                }
            } else if (!pipe_out && pipe.MaximumPacketSize >= 7) {
                pipe_out = pipe.PipeId;
            }
        }
        if (!pipe_in_) return false;
        io_.hEvent = CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if (!io_.hEvent) return false;

        // Quiz World's shared Buzz LDD clears the four handsets' output state before polling.
        const UCHAR number = usb_interface.bInterfaceNumber;
        const bool reset = write_lights(number,pipe_out,{});
        if (!reset) {
            if (WaitForSingleObject(stop_event,0) == WAIT_OBJECT_0) return false;
            fprintf(stderr,"[buzz-winusb] %04x:%04x LED reset failed; trying input\n",
                    unsigned(id_.vendor),unsigned(id_.product));
        }
        if (!begin_read()) return false;
        buzz_hid::lights[slot_].attach(unsigned(slot_),
            [this,number,pipe_out](const buzz_hid::LedReport& report) {
                return write_lights(number,pipe_out,report);
            },reset ? 0 : -1);
        return true;
    }

    // The light worker can write while the input thread has a pending read.
    // Keep its event, cancellation and completion completely independent.
    bool write_lights(UCHAR number, UCHAR pipe, const buzz_hid::LedReport& report)
    {
        OVERLAPPED operation{};
        operation.hEvent = CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if (!operation.hEvent) return false;
        std::array<UCHAR,7> output{};
        std::copy(report.begin()+1,report.end(),output.begin()); // omit HIDAPI report ID
        const WINUSB_SETUP_PACKET set_report{0x21,0x09,0x0200,number,static_cast<USHORT>(output.size())};
        ULONG bytes = 0;
        const BOOL sent = pipe ?
            WinUsb_WritePipe(usb_,pipe,output.data(),static_cast<ULONG>(output.size()),&bytes,&operation) :
            WinUsb_ControlTransfer(usb_,set_report,output.data(),static_cast<ULONG>(output.size()),&bytes,&operation);
        bool ok = false;
        if (sent || GetLastError() == ERROR_IO_PENDING) {
            HANDLE events[]{operation.hEvent,stop_event};
            if (sent || WaitForMultipleObjects(2,events,FALSE,500) == WAIT_OBJECT_0) {
                ok = WinUsb_GetOverlappedResult(usb_,&operation,&bytes,FALSE) && bytes == output.size();
            } else {
                CancelIoEx(file_,&operation);
                WinUsb_GetOverlappedResult(usb_,&operation,&bytes,TRUE);
            }
        }
        CloseHandle(operation.hEvent);
        return ok;
    }

    void reset_operation()
    {
        const auto event = io_.hEvent;
        ResetEvent(event);
        io_ = {};
        io_.hEvent = event;
    }

    bool submitted(BOOL completed)
    {
        if (!completed) return GetLastError() == ERROR_IO_PENDING;
        SetEvent(io_.hEvent);
        return true;
    }

    void cancel()
    {
        if (!pending_) return;
        CancelIoEx(file_,&io_);
        ULONG bytes = 0;
        WinUsb_GetOverlappedResult(usb_,&io_,&bytes,TRUE);
        pending_ = false;
    }

    void close()
    {
        if (slot_ >= 0) buzz_hid::lights[slot_].detach();
        cancel();
        if (io_.hEvent) CloseHandle(io_.hEvent);
        if (usb_) WinUsb_Free(usb_);
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
        io_ = {};
        usb_ = nullptr;
        file_ = INVALID_HANDLE_VALUE;
    }

    const buzz_hid::ReceiverId id_;
    int slot_ = -1;
    HANDLE file_ = INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE usb_ = nullptr;
    OVERLAPPED io_{};
    UCHAR pipe_in_ = 0;
    ULONG packet_size_ = 0;
    std::array<UCHAR,1024> input_{};
    bool pending_ = false;
    bool connected_ = false;
    bool require_neutral_ = false;
};

void run()
{
    std::array<std::unique_ptr<Receiver>,2> receivers;
    std::vector<std::wstring> previous_failures;
    ULONGLONG next_scan = 0;
    while (WaitForSingleObject(stop_event,0) == WAIT_TIMEOUT) {
        const auto now = GetTickCount64();
        if (now >= next_scan) {
            next_scan = now+scan_interval;
            std::vector<std::wstring> failures;
            for (const auto& candidate : discover()) {
                auto vacant = std::find(receivers.begin(),receivers.end(),nullptr);
                if (vacant == receivers.end() || WaitForSingleObject(stop_event,0) != WAIT_TIMEOUT) break;
                if (std::any_of(receivers.begin(),receivers.end(),[&](const auto& receiver) {
                    return receiver && receiver->instance == candidate.instance;
                })) continue;

                auto receiver = std::make_unique<Receiver>(candidate.instance,candidate.id);
                const int slot = receiver->claim_slot();
                if (slot < 0) break;
                if (!receiver->open(candidate.paths)) {
                    if (std::find(previous_failures.begin(),previous_failures.end(),candidate.instance) ==
                        previous_failures.end()) {
                        fprintf(stderr,"[buzz-winusb] %04x:%04x: %s\n",
                            unsigned(candidate.id.vendor),unsigned(candidate.id.product),
                            candidate.paths.empty() ? "no WinUSB interface path" :
                            "could not open a usable interrupt IN endpoint");
                    }
                    failures.push_back(candidate.instance);
                } else {
                    *vacant = std::move(receiver);
                    fprintf(stderr,"[buzz-winusb] receiver %d %04x:%04x opened -> P%d-P%d (hardware-unverified)\n",
                            slot+1,unsigned(candidate.id.vendor),unsigned(candidate.id.product),slot*4+1,slot*4+4);
                }
            }
            previous_failures = std::move(failures);
        }

        HANDLE events[3]{stop_event};
        unsigned indexes[2]{};
        DWORD count = 1;
        for (unsigned index = 0; index < receivers.size(); ++index) {
            if (!receivers[index]) continue;
            indexes[count-1] = index;
            events[count++] = receivers[index]->event();
        }
        const auto after_scan = GetTickCount64();
        const DWORD wait = WaitForMultipleObjects(count,events,FALSE,
            after_scan < next_scan ? static_cast<DWORD>(next_scan-after_scan) : 0);
        if (wait == WAIT_TIMEOUT) continue;
        if (wait == WAIT_OBJECT_0 || wait >= WAIT_OBJECT_0+count) break;
        // Handle all completed reads before rearming the wait, so a busy receiver
        // does not starve the other slot.
        for (DWORD i = 1; i < count; ++i) {
            if (WaitForSingleObject(events[i],0) != WAIT_OBJECT_0) continue;
            auto& receiver = receivers[indexes[i-1]];
            if (!receiver->finish_read()) receiver.reset();
        }
    }
}

unsigned __stdcall worker_entry(void*)
{
    try {
        run();
    } catch (const std::exception& e) {
        fprintf(stderr,"[buzz-winusb] input stopped: %s\n",e.what());
    }
    return 0;
}
}

void start(ClaimSlot claim_slot, ReleaseSlot release_slot)
{
    if (worker) return;
    claim_receiver_slot = claim_slot;
    release_receiver_slot = release_slot;
    stop_event = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if (!stop_event) {
        fprintf(stderr,"[buzz-winusb] could not create stop event\n");
        return;
    }
    worker = reinterpret_cast<HANDLE>(_beginthreadex(nullptr,0,worker_entry,nullptr,0,nullptr));
    if (!worker) {
        fprintf(stderr,"[buzz-winusb] could not start input worker\n");
        CloseHandle(stop_event);
        stop_event = nullptr;
        return;
    }
    fprintf(stderr,"[buzz-winusb] watching for Buzz receivers (hardware-unverified)\n");
}

void stop()
{
    if (!worker) return;
    SetEvent(stop_event);
    WaitForSingleObject(worker,INFINITE);
    CloseHandle(worker);
    worker = nullptr;
    CloseHandle(stop_event);
    stop_event = nullptr;
}
}
