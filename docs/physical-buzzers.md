# Physical Buzz receivers

Windows, Linux (including Steam Deck), macOS and Android enable experimental
input for original Sony wired `054c:0002` and wireless `054c:1000` receivers.
Both models are **hardware-unverified** on every platform. The port reads
buttons and mirrors the game's four handset lights per receiver. Pair
wireless handsets with the USB receiver before playing.

## Player experience

Connect the receiver before launch or while playing. Open **Controls** to
check each group. **Ready** means the input provider started. **Connected**
means it opened a receiver. Neither status confirms wireless pairing.

- Windows uses the system HID driver and RawInput.
- macOS and Linux use SDL2 HIDAPI with a 20-button joystick fallback.
  Linux needs user access to the matching hidraw or joystick device.
  If neither is accessible, check the device permissions and local udev
  rules for the two IDs. Keep the game running as a normal user.
- Android requires USB host mode and a data-capable adapter. Grant the
  system USB prompt for each receiver. If denied, unplug and reconnect
  to retry. The app scans while in the foreground every two seconds.

### Windows receiver drivers

The Windows game supports original Buzz receivers over Raw Input. It recognizes
Sony wired `054c:0002`, Sony wireless `054c:1000`, and Logitech wireless
`046d:c220`. All three also have an experimental WinUSB path based on the
original Quiz World USB driver. The WinUSB path needs verification on
physical receivers, including the red light pattern on Logitech handsets.

## Player experience

Plug in a receiver using its existing Windows driver. The game uses Raw
Input when the receiver has a standard HID driver. It discovers receivers
bound to WinUSB automatically, including the Zadig setup described for
Logitech in [Issue #23](https://github.com/mario910/buzz-quizworld-recomp/issues/23).
Wireless handsets must already be paired with their receiver.

To verify a receiver on WinUSB, open **Controllers** in the PC menu and use
the game's buzzer test to check all five buttons on each handset.
Under `[buzz-winusb]`, the game log records which USB ID it opened, whether
initialization failed, and the length of the first input report.

Receiver 1 maps to players 1-4. Receiver 2 maps to players 5-8 and requires the
existing eight-buzzer setting and a game restart. It does not silently change
the virtual USB topology or the game's chosen contestant count. Initial slots
are assigned in device-interface order within each provider. Raw Input
is scanned first on startup. Unplugging a receiver preserves the other slot. Changing USB ports between launches
can change interface order. Persistent per-device reassignment is not provided.

For mixed play, join with fixed-number handsets first. Automatic pads,
keyboards and phones skip places claimed by those handsets. An idle USB
receiver reserves no places. Pressing a fixed-number handset whose player
already belongs to another device sends input to that same player.
Removing a receiver releases its claims, held buttons and retained taps.

Physical buzzers have no START. Open the menu with Escape or Android Back,
then use blue/orange for up/down, yellow/green to adjust and red
to confirm. Return/Back rows are reachable using the handset. No delayed button
chord is added to gameplay. Menu capture and held-input release gates apply to
physical receivers as they do to keyboard and XInput.

For diagnostic A/B only, set `BUZZ_PHYSICAL_BUZZERS=0` before launch to
disable both physical receiver providers. Physical support is independent
of `BUZZ_PC_OVERLAY=0` or an overlay initialization failure. Ordinary play needs
no environment variables, Python, PowerShell, DLL downloads or HID polling tool.

## Handset lights

The game controls the red buttons' lights, including the blinking pattern
on the join screen. Each receiver follows its own four-bit state. The second
group stays dark in four-player mode. Reconnecting restores the latest state.
The game attempts to switch off the lights on normal shutdown. A sudden
disconnect or forced termination may leave the last state visible.

The [Sony driver mapping](https://raw.githubusercontent.com/torvalds/linux/master/drivers/hid/hid-sony.c)
and [wired report descriptor](https://gist.github.com/AJFaraday/d9cb53f2583d6f5c2eaf)
give a seven-byte output payload. It starts with zero, has one byte per
handset in order (00 off, FF on), then ends with two zeros. The port
generates this fixed payload from four bits. It never forwards guest bytes.

- Windows uses a separate shared [HID write handle](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/sending-hid-reports)
  for receivers exposing an eight-byte output report including the ID.
- Windows WinUSB uses the interrupt OUT pipe when present and falls back
  to HID SET_REPORT when there is no suitable pipe. Its seven-byte writes
  have separate completion events from the ongoing input reads.
- Linux and macOS use [SDL_hid_write](https://wiki.libsdl.org/SDL2/SDL_hid_write)
  with a leading zero report ID. The joystick fallback provides buttons
  only. On Linux, check both read and write access to the matching hidraw device.
- Android sends HID SET_REPORT through [USB control transfers](https://developer.android.com/reference/android/hardware/usb/UsbDeviceConnection#controlTransfer(int,int,int,int,byte%5B%5D,int,int))
  without the ID prefix. Pausing requests lights off and resuming restores
  the current pattern.

Output runs on receiver threads. A write error disables further LED updates
on that connection and leaves input available. Reconnect to retry.
For diagnostics, set `BUZZ_TRACE_LEDS=1` before launch. The log shows
the requested receiver and hexadecimal light mask. It cannot confirm
physical illumination.

For a suspected multiplayer stall, set `BUZZ_TRACE_PLAYERS=1` before launch.
The host logs player masks on changes and every five seconds while USB input
polling continues. Bit 0 represents P1 and bit 7 represents P8. `active`
shows players with button input in the sampled state, `local` and `phones`
show reservations, and `game` is the player set inferred from the LEDs.
The trace omits button choices and pairing credentials. If a category stalls,
record the round, category, expected player and time of a test press. Keep the
log from the last successful selection through at least ten seconds after the
stall. Continued polling alone cannot confirm that game logic handled a press.

## SDL and Android

`port/buzzer_hid_sdl.h` reads up to 32 queued packets per receiver per
frame using [SDL's zero-timeout read](https://wiki.libsdl.org/SDL2/SDL_hid_read_timeout).
The adapter selects one API per product ID to avoid duplicate button presses.
Two identical receivers need to be accessible through the same API.

`BuzzUsb.java` uses [Android USB host](https://developer.android.com/develop/connectivity/usb/host)
and [UsbRequest](https://developer.android.com/reference/android/hardware/usb/UsbRequest)
to read interrupt IN endpoints on worker threads. An OUT endpoint is optional.
The activity discards late callbacks after a disconnect. Pausing or losing
focus suppresses gameplay and requires a release before the next answer.

Both raw readers use the five-byte layout of the
[wired HID descriptor](https://gist.github.com/AJFaraday/d9cb53f2583d6f5c2eaf).
The first two bytes are axes. The following 20 low bits are the buttons.
A leading zero report ID is accepted. Unexpected lengths or prefixes
suspend input until a neutral report. The wireless layout needs confirmation.

## Windows RawInput

`port/buzzer_hid_win32.cpp` owns RawInput registration and device lifetimes.
It caches the OS's preparsed capabilities at attachment and uses HidP button
usages, not hard-coded byte offsets from the game's virtual USB reports.
`port/buzzer_hid.h` contains the portable usage/layout/report contract. All 20
button usages must be accounted for; ambiguous, incomplete or excessively large
capabilities are rejected. Buttons are ordered red/yellow/green/orange/blue
within each five-button handset.

RawInput registration does not include keyboard/mouse collections, use
NOLEGACY, capture other windows, replace drivers or write feature reports.
Background reports track releases; the router suppresses unfocused gameplay
and requires held buttons to be released before refocusing can answer again.
Unknown controllers' report bodies are not read. Device paths/serials are not
logged or saved. Enumeration happens on attachment/hotplug, not every frame;
there is no disk polling or per-report logging.

Packet sizes, counts, report IDs and usage-list sizes are bounded and checked
before decoding. Unnumbered reports with/without the zero ID prefix are
normalized to the HidP buffer size. Numbered reports require the exact declared
length; shorter variable-size variants are not guessed. Separate report IDs
retain independent button state. Unrelated status report IDs are ignored, not
interpreted as button releases. Malformed input releases/suspends that receiver
until every button-report group has reported neutral input.

WM_INPUT is still passed to DefWindowProc for OS cleanup. Shutdown unregisters
this window's joystick/gamepad subscriptions and releases held inputs. HID
failure leaves keyboard/XInput and the rest of the game available.

`port/buzzer_winusb.cpp` uses the WinUSB device interface registered by Zadig
or Windows. It verifies the receiver's USB ID, resets the output state with a
seven-byte zero report, and reads buttons from the 20 low bits in bytes 2–4.
The original `BCES00647` EU 1.00 executable registers `buzzer9` at
`0x008BB1B0` and uses the same callbacks as the Sony IDs. This is the basis for
the layout and initialization. WinUSB input runs on a worker and shares the
same two receiver slots and input router as Raw Input. Both providers use
the same list of exact USB IDs and can run at the same time.

## Verification

- `buzzer-hid` covers all 20 usages, raw packets, ID allowlist, report prefixes,
  length checks, descriptor coverage, duplicate/unknown usages, multiple report
  IDs, state isolation and transactional failures.
- `buzzer-hid-sdl` exercises the adapter with simulated HID and joystick
  devices, short taps, invalid packets, hotplug, duplicate filtering, all 16
  LED masks, failed writes, reconnect and teardown.
- `buzzer-sdl-virtual` runs the input router with two virtual receivers in
  SDL2 2.24 or newer. On an isolated macOS or Linux desktop with no real
  controllers attached, configure the tests with
  `cmake -S tests -B build-tests -DBUZZ_TEST_SDL_VIRTUAL=ON`, then build
  and run `ctest --test-dir build-tests -R buzzer --output-on-failure`.
- `buzzer-hid-win32` (Windows): the real RawInput adapter compiled with synthetic
  Windows/HidP reads; two receivers, sorted slots, unknown-device filtering,
  batched reports, invalid-capability rejection, malformed-packet suspension,
  neutral recovery, independent LED writes, denied write access, hotplug and
  teardown. No actual device registration occurs.
- `buzzer-winusb` (Windows): exercises discovery filtering for all three USB
  IDs. Synthetic interrupt and control transfers verify the startup write,
  button decoding, short-report recovery and cancellation on shutdown. The
  Raw Input test also exercises shared receiver slots.
- `buzzer-host-menu` (Windows): the real input router with synthetic OS reads;
  physical/keyboard/XInput isolation, receiver-2 topology masking, player 8,
  menu capture, background suppression, release gates and disconnection.

For hardware validation, try both models separately and together. Check all
five colours on each handset, a simultaneous press, a quick tap, holding red
through menu close and focus loss, and unplugging receiver one while player
eight answers. Check that the blinking lights match the join screen and
that each joined handset stays lit when the others blink. Verify shutdown,
reconnection and Android permission denial, retry and resume as well.

The local game integration test checks registration during a bounded D3D12 boot
and menu operation with no working receiver. It cannot prove real descriptor,
dongle, radio, handset timing, LED or OS-driver compatibility. Keep the
hardware-unverified label until working hardware has been tested.

## Primary references

Device IDs and button numbering were checked against the Linux project's
[device ID definitions](https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux/+/refs/heads/master/drivers/hid/hid-ids.h)
and [Buzz mapping documentation](https://raw.githubusercontent.com/torvalds/linux/master/drivers/hid/hid-sony.c).
These are protocol facts; no Linux driver code or report descriptor is copied
into the port.
RPCS3 [lists the Logitech ID under Buzz controllers](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/lv2/sys_usbd.cpp)
for USB passthrough. Its wider Sony passthrough ranges are not evidence that
every ID in those ranges is a Buzz receiver or shares the host HID layout.

Windows integration follows Microsoft's [RawInput lifecycle](https://learn.microsoft.com/en-us/windows/win32/inputdev/using-raw-input),
[HID report size/ID contract](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/hidpi/ns-hidpi-_hidp_caps)
and [button-usage API](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/hidpi/nf-hidpi-hidp_getusages).
