package org.buzzrecomp.game;

import android.app.Service;
import android.content.Intent;
import android.os.IBinder;
import android.os.ParcelFileDescriptor;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * Runs one BuzzPrepare command line (libbuzzprepare.so) in the ":prepare"
 * process. Qt for Android needs the Java VM, so BuzzPrepare cannot run as a
 * separate executable; a process of its own keeps Qt's global state and exit
 * paths away from the UI, and ends when the command finishes.
 *
 * Extras: "args" (String[]), "log" and "status" (file paths), optional "uris"
 * (content URIs): each "@N" argument becomes /proc/self/fd/F for uris[N], so
 * BuzzPrepare reads the files the user picked without copying them.
 */
public class PrepareService extends Service {
    static native int runNative(String[] args, String logPath);

    /** HTTPS for BuzzPrepare's pinned downloads; the caller verifies size and SHA-256. */
    static byte[] fetch(String url, int limit) {
        HttpURLConnection connection = null;
        try {
            connection = (HttpURLConnection) new URL(url).openConnection();
            connection.setInstanceFollowRedirects(false);
            connection.setRequestProperty("Accept-Encoding", "identity");
            connection.setConnectTimeout(15000);
            connection.setReadTimeout(15000);
            if (connection.getResponseCode() != 200) return null;
            ByteArrayOutputStream body = new ByteArrayOutputStream();
            try (InputStream stream = connection.getInputStream()) {
                byte[] buffer = new byte[16384];
                for (int n; (n = stream.read(buffer)) > 0; ) {
                    body.write(buffer, 0, n);
                    if (body.size() > limit) return null;
                }
            }
            return body.toByteArray();
        } catch (Exception error) {
            return null;
        } finally {
            if (connection != null) connection.disconnect();
        }
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null) { stopSelf(); return START_NOT_STICKY; }
        final String[] args = intent.getStringArrayExtra("args");
        final String[] uris = intent.getStringArrayExtra("uris");
        final String log = intent.getStringExtra("log"), status = intent.getStringExtra("status");
        new Thread(() -> {
            int result = 126;
            List<ParcelFileDescriptor> open = new ArrayList<>();
            try {
                List<String> command = new ArrayList<>();
                for (String arg : args) {
                    if (uris != null && arg.matches("@[0-9]+")) {
                        ParcelFileDescriptor descriptor = getContentResolver().openFileDescriptor(
                            android.net.Uri.parse(uris[Integer.parseInt(arg.substring(1))]), "r");
                        open.add(descriptor);
                        arg = "/proc/self/fd/" + descriptor.getFd();
                    }
                    command.add(arg);
                }
                // Qt Core's JNI_OnLoad records the VM before BuzzPrepare starts.
                System.loadLibrary("Qt6Core_arm64-v8a");
                System.loadLibrary("buzzprepare");
                result = runNative(command.toArray(new String[0]), log);
            } catch (Throwable error) {
                try (FileOutputStream stream = new FileOutputStream(log, true)) {
                    stream.write(("Preparation stopped: " + error + "\n").getBytes(StandardCharsets.UTF_8));
                } catch (Exception ignored) { }
            }
            for (ParcelFileDescriptor descriptor : open) {
                try { descriptor.close(); } catch (Exception ignored) { }
            }
            try (FileOutputStream stream = new FileOutputStream(new File(status))) {
                stream.write(Integer.toString(result).getBytes(StandardCharsets.UTF_8));
            } catch (Exception ignored) { }
            android.os.Process.killProcess(android.os.Process.myPid());
        }, "BuzzPrepare").start();
        return START_NOT_STICKY;
    }
}
