package org.buzzrecomp.game;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import org.json.JSONObject;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.List;
import java.util.UUID;

/**
 * Custom Vulkan drivers (AdrenoTools packages). Each import is copied into
 * files/drivers/<id>, so the original ZIP may be deleted and any installed
 * driver can be chosen again later. The choice applies from the next start.
 */
final class DriverStore {
    static final class Driver {
        final String id, name, version, library;
        Driver(String id, String name, String version, String library) {
            this.id = id; this.name = name; this.version = version; this.library = library;
        }
        String label() { return version.isEmpty() || name.contains(version) ? name : name + " " + version; }
    }
    private final Context context;
    DriverStore(Context context) { this.context = context.getApplicationContext(); }

    File root() { return new File(context.getFilesDir(), "drivers"); }
    private SharedPreferences preferences() { return context.getSharedPreferences("android", Context.MODE_PRIVATE); }
    String selected() { return preferences().getString("driver", ""); }
    void select(String id) {
        if (id == null || id.isEmpty()) preferences().edit().remove("driver").commit();
        else preferences().edit().putString("driver", id).commit();
    }

    List<Driver> list() {
        List<Driver> result = new ArrayList<>();
        File[] folders = root().listFiles();
        if (folders == null) return result;
        java.util.Arrays.sort(folders, (a, b) -> Long.compare(a.lastModified(), b.lastModified()));
        for (File folder : folders) {
            try { result.add(read(folder)); } catch (Exception ignored) { }
        }
        return result;
    }
    Driver find(String id) {
        if (id == null || id.isEmpty() || !id.matches("[A-Za-z0-9-]{1,64}")) return null;
        try { return read(new File(root(), id)); } catch (Exception error) { return null; }
    }

    static Driver read(File dir) throws Exception {
        File json = new File(dir, "meta.json");
        if (json.length() > 65536) throw new IOException("meta.json is too large");
        JSONObject meta = new JSONObject(new String(Files.readAllBytes(json.toPath()), StandardCharsets.UTF_8));
        String library = meta.getString("libraryName");
        if (meta.getInt("schemaVersion") != 1 || meta.getInt("minApi") > Build.VERSION.SDK_INT ||
            !library.matches("[A-Za-z0-9_+.-]{1,157}\\.so") || !new File(dir, library).isFile())
            throw new IOException("Unsupported driver package");
        DriverArchive.validateElf(new File(dir, library));
        String name = meta.getString("name").trim();
        String version = meta.optString("driverVersion", "").trim();
        if (name.isEmpty()) name = "Custom driver";
        return new Driver(dir.getName(), name, version, library);
    }

    /** Copies the package into the app and returns it; an identical driver already installed is returned instead. */
    Driver install(InputStream input) throws Exception {
        root().mkdirs();
        File dir = new File(root(), UUID.randomUUID().toString());
        try {
            DriverArchive.extract(input, dir);
            Driver driver = read(dir);
            String digest = digest(new File(dir, driver.library));
            for (Driver other : list()) {
                if (other.id.equals(driver.id)) continue;
                if (digest.equals(digest(new File(new File(root(), other.id), other.library)))) {
                    DriverArchive.remove(dir);
                    return other;
                }
            }
            return driver;
        } catch (Exception error) {
            DriverArchive.remove(dir);
            throw error;
        }
    }

    boolean remove(String id) {
        Driver driver = find(id);
        if (driver == null) return false;
        if (id.equals(selected())) select("");
        DriverArchive.remove(new File(root(), id));
        return !new File(root(), id).exists();
    }

    private static String digest(File file) throws Exception {
        MessageDigest sha = MessageDigest.getInstance("SHA-256");
        try (InputStream in = new FileInputStream(file)) {
            byte[] buffer = new byte[65536];
            int count;
            while ((count = in.read(buffer)) > 0) sha.update(buffer, 0, count);
        }
        StringBuilder text = new StringBuilder();
        for (byte b : sha.digest()) text.append(String.format("%02x", b));
        return text.toString();
    }
}
