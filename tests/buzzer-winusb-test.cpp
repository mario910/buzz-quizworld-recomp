#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winusb.h>
#include <algorithm>
#include <cstring>
#include <cstdint>
#include <stdexcept>
#include <iostream>

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

USHORT product = 0xc220;
bool interrupt_out = false;
unsigned controls = 0, writes = 0, cancellations = 0, releases = 0;
ULONG result_bytes = 0;
PUCHAR read_buffer = nullptr;
bool online = false;
uint32_t buttons = 0;

HANDLE fake_open(LPCWSTR,DWORD access,DWORD,LPSECURITY_ATTRIBUTES,DWORD,DWORD flags,HANDLE) {
    check(access == (GENERIC_READ | GENERIC_WRITE) && flags == FILE_FLAG_OVERLAPPED,"Overlapped WinUSB handle");
    return CreateEventW(nullptr,TRUE,FALSE,nullptr);
}
BOOL fake_initialize(HANDLE file, PWINUSB_INTERFACE_HANDLE usb) { *usb = file; return TRUE; }
BOOL fake_free(WINUSB_INTERFACE_HANDLE) { return TRUE; }
BOOL fake_descriptor(WINUSB_INTERFACE_HANDLE,UCHAR type,UCHAR,USHORT,PUCHAR data,ULONG size,PULONG received) {
    check(type == USB_DEVICE_DESCRIPTOR_TYPE && size == sizeof(USB_DEVICE_DESCRIPTOR),"Read the USB device descriptor");
    USB_DEVICE_DESCRIPTOR descriptor{};
    descriptor.idVendor = 0x046d;
    descriptor.idProduct = product;
    std::memcpy(data,&descriptor,size);
    *received = size;
    return TRUE;
}
BOOL fake_interface(WINUSB_INTERFACE_HANDLE,UCHAR alternate,PUSB_INTERFACE_DESCRIPTOR descriptor) {
    check(alternate == 0,"Use the receiver's primary alternate setting");
    descriptor->bInterfaceNumber = 2;
    descriptor->bNumEndpoints = interrupt_out ? 2 : 1;
    return TRUE;
}
BOOL fake_pipe(WINUSB_INTERFACE_HANDLE,UCHAR,UCHAR index,PWINUSB_PIPE_INFORMATION pipe) {
    *pipe = {};
    pipe->PipeType = UsbdPipeTypeInterrupt;
    pipe->MaximumPacketSize = 8;
    pipe->PipeId = index == 0 ? 0x83 : 0x03;
    return TRUE;
}
BOOL output(PUCHAR bytes, ULONG size) {
    check(size == 7 && std::all_of(bytes,bytes+size,[](UCHAR v){return v == 0;}),
          "Quiz World initialization is seven zero bytes");
    result_bytes = size;
    return TRUE;
}
BOOL fake_control(WINUSB_INTERFACE_HANDLE,WINUSB_SETUP_PACKET packet,PUCHAR bytes,ULONG size,PULONG written,LPOVERLAPPED) {
    check(packet.RequestType == 0x21 && packet.Request == 0x09 && packet.Value == 0x0200 &&
          packet.Index == 2 && packet.Length == size,"Set the output report on the discovered interface");
    check(written != nullptr,"WinUSB control transfers with data need a byte count");
    ++controls;
    return output(bytes,size);
}
BOOL fake_write(WINUSB_INTERFACE_HANDLE,UCHAR pipe,PUCHAR bytes,ULONG size,PULONG,LPOVERLAPPED) {
    check(pipe == 0x03,"Use the discovered interrupt OUT endpoint");
    ++writes;
    return output(bytes,size);
}
BOOL fake_read(WINUSB_INTERFACE_HANDLE,UCHAR pipe,PUCHAR bytes,ULONG size,PULONG,LPOVERLAPPED) {
    check(pipe == 0x83 && size == 8,"Use the discovered interrupt IN endpoint and packet size");
    read_buffer = bytes;
    SetLastError(ERROR_IO_PENDING);
    return FALSE;
}
BOOL fake_cancel(HANDLE,LPOVERLAPPED) { ++cancellations; return TRUE; }
BOOL fake_result(WINUSB_INTERFACE_HANDLE,LPOVERLAPPED,PULONG bytes,BOOL) { *bytes = result_bytes; return TRUE; }
}

#define CreateFileW fake_open
#define CancelIoEx fake_cancel
#define WinUsb_Initialize fake_initialize
#define WinUsb_Free fake_free
#define WinUsb_GetDescriptor fake_descriptor
#define WinUsb_QueryInterfaceSettings fake_interface
#define WinUsb_QueryPipe fake_pipe
#define WinUsb_ControlTransfer fake_control
#define WinUsb_WritePipe fake_write
#define WinUsb_ReadPipe fake_read
#define WinUsb_GetOverlappedResult fake_result
#include "../port/buzzer_winusb.cpp"
#undef CreateFileW
#undef CancelIoEx
#undef WinUsb_Initialize
#undef WinUsb_Free
#undef WinUsb_GetDescriptor
#undef WinUsb_QueryInterfaceSettings
#undef WinUsb_QueryPipe
#undef WinUsb_ControlTransfer
#undef WinUsb_WritePipe
#undef WinUsb_ReadPipe
#undef WinUsb_GetOverlappedResult

void buzz_input_physical_state(unsigned slot, uint32_t mask, bool connected) {
    check(slot == 1,"Publish to the shared slot selected at attach");
    online = connected;
    buttons = mask;
}

int main() {
    try {
        using namespace buzz_winusb;
        stop_event = CreateEventW(nullptr,TRUE,FALSE,nullptr);
        check(stop_event != nullptr,"Create the test stop event");
        claim_receiver_slot = [](const std::wstring&){return 1;};
        release_receiver_slot = [](unsigned slot){++releases;buzz_input_physical_state(slot,0,false);};

        const std::vector<std::wstring> paths{L"synthetic WinUSB path"};
        {
            Receiver receiver(L"logitech");
            check(receiver.claim_slot() == 1 && receiver.open(paths),"Open Logitech receiver");
            check(controls == 1 && writes == 0 && !online,"Use HID SET_REPORT and wait for input");
            const auto send = [&](uint32_t mask, ULONG size) {
                const auto report = buzz_usb::report_mask(mask);
                std::copy(report.begin(),report.end(),read_buffer);
                result_bytes = size;
                check(receiver.finish_read(),"Keep reading after each completion");
            };
            send(1u << 19,5);
            check(online && buttons == (1u << 19),"Route Logitech input including the fourth handset");
            send(0,4);
            check(!online && !buttons,"A short packet releases held buttons");
            send(1,5);
            check(!online,"Wait for neutral input after a short packet");
            send(0,5);
            check(online && !buttons,"Recover after a neutral report");
        }
        check(!online && cancellations == 1 && releases == 1,"Teardown cancels the outstanding read and releases its slot");

        interrupt_out = true;
        {
            Receiver receiver(L"logitech");
            check(receiver.claim_slot() == 1 && receiver.open(paths) && writes == 1 && controls == 1,
                  "Prefer interrupt OUT when present");
        }
        product = 0xc221;
        {
            Receiver receiver(L"other device");
            check(receiver.claim_slot() == 1 && !receiver.open(paths) && controls == 1 && writes == 1,
                  "Reject an unexpected USB ID before writing");
        }
        CloseHandle(stop_event);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
