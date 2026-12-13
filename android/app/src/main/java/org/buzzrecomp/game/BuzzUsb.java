package org.buzzrecomp.game;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.hardware.usb.*;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.widget.Toast;
import java.nio.ByteBuffer;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Map;
import java.util.TreeMap;
import java.util.concurrent.TimeoutException;

// These HID interfaces can have only interrupt IN. SDL2's Android HID USB
// driver requires an OUT endpoint too, so use Android's USB host API directly.
final class BuzzUsb extends BroadcastReceiver {
    private static final String PERMISSION = "org.buzzrecomp.game.BUZZ_USB_PERMISSION";
    private final BuzzActivity owner;
    private final UsbManager manager;
    private final Reader[] slots = new Reader[2];
    private final HashSet<String> attempted = new HashSet<>();
    private final HashSet<String> failed = new HashSet<>();
    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean closed;
    private volatile boolean resumed;
    private String pending;
    // Some hosts deliver ATTACHED only as an activity intent. Discover
    // connections made while playing without launching the game on plug-in.
    private final Runnable refresh = new Runnable() {
        @Override public void run() {
            if (!resumed || closed || manager == null) return;
            scan(false);
            handler.postDelayed(this, 2000);
        }
    };

    void resume() {
        resumed = true;
        handler.removeCallbacks(refresh);
        refresh.run();
    }

    void pause() {
        resumed = false;
        handler.removeCallbacks(refresh);
    }

    BuzzUsb(BuzzActivity activity) {
        owner = activity;
        manager = activity.getSystemService(UsbManager.class);
        if (manager == null) BuzzActivity.nativeUsbHost(false);
        IntentFilter filter = new IntentFilter(PERMISSION);
        filter.addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED);
        filter.addAction(UsbManager.ACTION_USB_DEVICE_DETACHED);
        if (Build.VERSION.SDK_INT >= 33)
            activity.registerReceiver(this, filter, Context.RECEIVER_NOT_EXPORTED);
        else activity.registerReceiver(this, filter);
    }

    @Override public void onReceive(Context context, Intent intent) {
        scan(PERMISSION.equals(intent.getAction()));
    }

    private void disconnect(int slot) {
        Reader reader = slots[slot];
        if (reader == null) return;
        slots[slot] = null;
        reader.stopped = true;
        BuzzActivity.nativeUsbReport(slot, null);
    }

    void close() {
        closed = true;
        pause();
        owner.unregisterReceiver(this);
        for (int i=0; i<slots.length; ++i) disconnect(i);
        BuzzActivity.nativeUsbHost(false);
    }

    private void notice(String message) {
        Toast.makeText(owner, message, Toast.LENGTH_LONG).show();
    }

    private void scan(boolean permissionResult) {
        if (closed || manager == null) return;
        try {
            Map<String,UsbDevice> devices = new TreeMap<>(manager.getDeviceList());
            attempted.retainAll(devices.keySet());
            failed.retainAll(devices.keySet());
            if (pending != null && !devices.containsKey(pending)) pending = null;
            if (pending != null && permissionResult) {
                // Immutable replies carry no result extras. Check the OS grant.
                if (!manager.hasPermission(devices.get(pending)))
                    notice("Buzz USB access denied. Reconnect the receiver to retry.");
                pending = null;
            }
            for (int i=0; i<slots.length; ++i) {
                Reader reader = slots[i];
                if (reader != null && !devices.containsKey(reader.device.getDeviceName()))
                    disconnect(i);
            }
            if (!resumed) return;
            for (UsbDevice device : devices.values()) {
                int pid = device.getProductId();
                if (device.getVendorId()!=0x054c || (pid!=0x0002 && pid!=0x1000)) continue;
                String name = device.getDeviceName();
                if (failed.contains(name)) continue;
                int free = -1;
                for (int i=slots.length-1; i>=0; --i) {
                    if (slots[i]==null) free=i;
                    else if (slots[i].device.equals(device)) { free=-1; break; }
                }
                if (free<0) continue;
                if (!manager.hasPermission(device)) {
                    if (pending != null || !attempted.add(name)) continue;
                    Intent intent = new Intent(PERMISSION).setPackage(owner.getPackageName());
                    PendingIntent reply = PendingIntent.getBroadcast(owner, device.getDeviceId(),
                            intent, PendingIntent.FLAG_IMMUTABLE);
                    pending = name;
                    manager.requestPermission(device,reply);
                    return;
                }
                Reader reader = new Reader(device,free);
                slots[free] = reader;
                reader.start();
            }
        } catch (RuntimeException error) {
            pending = null;
            pause();
            notice("Buzz USB unavailable. Reconnect the receiver and reopen the game.");
        }
    }

    private final class Reader extends Thread {
        final UsbDevice device;
        final int slot;
        volatile boolean stopped;
        Reader(UsbDevice device, int slot) {
            super("Buzz USB " + (slot+1));
            this.device = device;
            this.slot = slot;
        }

        void publish(byte[] report) {
            owner.runOnUiThread(() -> {
                // A late completion must never affect a replacement device.
                if (slots[slot] == this) BuzzActivity.nativeUsbReport(slot,report);
            });
        }

        @Override public void run() {
            try {
                for (int i=0; i<device.getInterfaceCount() && !stopped; ++i) {
                    UsbInterface iface = device.getInterface(i);
                    if (iface.getInterfaceClass()!=UsbConstants.USB_CLASS_HID ||
                            iface.getInterfaceProtocol()!=0) continue;
                    for (int j=0; j<iface.getEndpointCount(); ++j) {
                        UsbEndpoint ep = iface.getEndpoint(j);
                        if (ep.getDirection()==UsbConstants.USB_DIR_IN &&
                                ep.getType()==UsbConstants.USB_ENDPOINT_XFER_INT &&
                                ep.getMaxPacketSize()>=5 && ep.getMaxPacketSize()<=1024) {
                            read(iface,ep);
                            return;
                        }
                    }
                }
            } catch (RuntimeException error) {
                // Permission loss and unplug can also abort requestWait.
            } finally {
                owner.runOnUiThread(() -> {
                    if (slots[slot] != this) return;
                    failed.add(device.getDeviceName());
                    disconnect(slot);
                    notice("Buzz USB disconnected. Reconnect the receiver to retry.");
                });
            }
        }

        final byte[] lights = new byte[7];
        int lastLights = -1;
        boolean ledFailed;

        void updateLights(UsbDeviceConnection connection, UsbInterface iface, boolean off) {
            if (ledFailed) return;
            try {
                int next = off ? 0 : BuzzActivity.nativeUsbLights(slot,lastLights,lights);
                if (next<0 || next==lastLights) return;
                if (off) Arrays.fill(lights,(byte)0);
                // HID SET_REPORT, Output, report ID zero. Works with IN-only interfaces.
                if (connection.controlTransfer(0x21,0x09,0x0200,iface.getId(),
                        lights,lights.length,100)==lights.length) {
                    lastLights=next;
                    return;
                }
            } catch (RuntimeException ignored) {
                // A failed output transfer must not disconnect the input reader.
            }
            android.util.Log.w("Buzz","USB LED output unavailable");
            ledFailed=true;
            if (lastLights>0 && !off) {
                Arrays.fill(lights,(byte)0);
                try {
                    connection.controlTransfer(0x21,0x09,0x0200,iface.getId(),lights,lights.length,100);
                } catch (RuntimeException ignored) {}
            }
        }

        void read(UsbInterface iface, UsbEndpoint endpoint) {
            UsbDeviceConnection connection = manager.openDevice(device);
            if (connection==null) return;
            try {
                if (!connection.claimInterface(iface,true)) return;
                UsbRequest request = new UsbRequest();
                try {
                    if (!request.initialize(connection,endpoint)) return;
                    ByteBuffer packet = ByteBuffer.allocateDirect(endpoint.getMaxPacketSize());
                    byte[] previous = null;
                    publish(new byte[0]); // connected, no buttons
                    while (!stopped) {
                        packet.clear();
                        if (!request.queue(packet)) break;
                        while (true) {
                            if (stopped) { request.cancel(); return; }
                            updateLights(connection,iface,!resumed);
                            try {
                                if (connection.requestWait(ledFailed?250:32)!=request) return;
                                break;
                            } catch (TimeoutException idle) {
                                // The same request is still queued.
                            }
                        }
                        packet.flip();
                        if (!packet.hasRemaining()) continue;
                        byte[] bytes = new byte[packet.remaining()];
                        packet.get(bytes);
                        if (!Arrays.equals(previous,bytes)) publish(bytes);
                        previous = bytes;
                    }
                } finally {
                    if (lastLights>0) updateLights(connection,iface,true);
                    request.close();
                    connection.releaseInterface(iface);
                }
            } finally {
                connection.close();
            }
        }
    }
}
