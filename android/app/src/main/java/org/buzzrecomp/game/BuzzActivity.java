package org.buzzrecomp.game;

import android.app.AlertDialog;
import android.content.Intent;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Build;
import android.os.Process;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.SurfaceHolder;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.Toast;
import android.widget.TextView;
import org.json.JSONObject;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.UUID;

public class BuzzActivity extends SDLActivity {
    private BuzzUsb usb;
    static native boolean nativeUsbHost(boolean available);
    static native void nativeUsbReport(int slot, byte[] packet);
    static native int nativeUsbLights(int slot, int previous, byte[] payload);
    private static final int IMPORT_DRIVER = 41;
    private boolean nativeReady, recovering, surfaceAvailable, windowFocused;
    private volatile boolean activityResumed, menuOpen;
    private int player, held;
    private FrameLayout panel;
    private LinearLayout buzzer;
    private Button playerButton;
    private final Button[] buttons = new Button[5];
    private static native void nativeConfigure(String hooks, String dir, String library, String status, String pending);
    private static native void nativeButtons(int player, int held, boolean cancel);
    private static native int nativePlayers();
    private static native long nativeFrames();
    private static native int nativePipelineWork();
    private static native String nativeStartupSnapshot();
    private final java.util.concurrent.ScheduledExecutorService sampler =
        java.util.concurrent.Executors.newSingleThreadScheduledExecutor();

    private void startTrace() {
        long build = 0;
        try {
            build = getPackageManager().getPackageInfo(getPackageName(), 0).getLongVersionCode();
        } catch (android.content.pm.PackageManager.NameNotFoundException ignored) {}
        StartupTrace trace = new StartupTrace(getFilesDir(), build, Build.VERSION.SDK_INT, !loadedDriver.isEmpty());
        sampler.scheduleWithFixedDelay(() -> {
            if (!activityResumed) return;
            try {
                if (trace.tick(nativeStartupSnapshot(), menuOpen)) sampler.shutdown();
            } catch (IOException | RuntimeException error) {
                android.util.Log.w("Buzz", "Startup trace unavailable", error);
                sampler.shutdown();
            }
        }, 0, 1, java.util.concurrent.TimeUnit.SECONDS);
    }
    private android.widget.ProgressBar loading;
    private final StartupProgress progress = new StartupProgress();
    // The last Vulkan frame (including its FPS overlay) can stay frozen while
    // the first studio pipelines compile. Keep this on Android's UI thread.
    private final Runnable checkLoading = new Runnable() {
        @Override public void run() {
            if (!activityResumed || panel == null || progress.finished) return;
            int work = nativePipelineWork();
            long now = android.os.SystemClock.uptimeMillis();
            boolean show = progress.update(now, menuOpen || !surfaceAvailable ? 0 : work);
            loading.setVisibility(show ? View.VISIBLE : View.GONE);
            if (show && progress.reportDue(now))
                android.util.Log.i("Buzz", "Startup frame awaiting submission, pipeline requests=" + work);
            if (!progress.finished) panel.postDelayed(this, 150);
        }
    };
    private static native void nativeSurfaceReady(boolean ready);
    private static native void nativeMenu();
    private static native boolean nativeDiagnosticCpuMask(int mask);
    private static native boolean nativeDiagnosticSamples(String file);
    private static native void nativeDiagnosticAudioMode(int mode);
    private static native void nativeDiagnosticSkipIntro();
    private SharedPreferences preferences() { return getSharedPreferences("android", MODE_PRIVATE); }
    private File pending() { return new File(getFilesDir(), "gpu-driver.pending"); }
    private void updateNativeVisibility() {
        if (nativeReady) nativeSurfaceReady(surfaceAvailable && activityResumed && windowFocused);
    }

    // Opt-in, debug-only device runs must end even if SDL/the guest stops
    // making progress. Do not call JNI, the UI thread or log/file flushes on
    // this deadline path: any of those may be the subsystem being diagnosed.
    private void armDiagnosticTimeout() {
        if ((getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) == 0) return;
        int seconds = getIntent().getIntExtra("buzz_test_seconds", 0);
        if (seconds == 0) return; // Ordinary play has no watchdog.
        // Up to 5 minutes: reaching the studio with scripted input takes ~2.
        if (seconds < 5 || seconds > 300) throw new IllegalArgumentException("buzz_test_seconds must be 5..300");
        final int ownPid = Process.myPid();
        final long deadline = android.os.SystemClock.elapsedRealtime() + seconds * 1000L;
        Thread watchdog = new Thread(() -> {
            long remaining;
            while ((remaining = deadline - android.os.SystemClock.elapsedRealtime()) > 0)
                android.os.SystemClock.sleep(Math.min(remaining, 500));
            Process.killProcess(ownPid);
        }, "BuzzTestDeadline");
        watchdog.setDaemon(true);
        watchdog.start();
        android.util.Log.i("Buzz", "Diagnostic process deadline armed: " + seconds + " seconds");
    }

    // Split build: files/game/module.json names the game version of the
    // device-built module. The shell's startup defaults read it from the
    // environment while libmain loads, so it is set before loading.
    private void exportGameFamily() {
        File manifest = new File(new File(getFilesDir(), "game"), "module.json");
        if (!manifest.isFile()) return;
        try {
            String text = new String(Files.readAllBytes(manifest.toPath()), StandardCharsets.UTF_8);
            String family = new JSONObject(text).getString("family");
            android.system.Os.setenv("BUZZ_GAME_FAMILY", family, true);
        } catch (Exception error) {
            android.util.Log.w("Buzz", "Unreadable game module manifest: " + error);
        }
    }

    @Override public void loadLibraries() {
        exportGameFamily();
        super.loadLibraries();
        nativeReady = true;
        // SDL2 also reads its orientation hint on Android. A resizable Vulkan
        // window otherwise overrides the manifest and switches to FULL_USER.
        nativeSetenv("SDL_IOS_ORIENTATIONS", "LandscapeLeft LandscapeRight");
        if ((getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0) {
            if (getIntent().getBooleanExtra("buzz_test_timeline", false)) {
                int timelineStart = getIntent().getIntExtra("buzz_test_timeline_start", 32);
                if (timelineStart < 5 || getIntent().getIntExtra("buzz_test_seconds", 0) < timelineStart + 18)
                    throw new IllegalArgumentException("Timeline diagnostic requires a bounded run that ends at least 18 seconds after the timeline start");
                nativeSetenv("PS3_FTRACE", timelineStart + ":10:" + new File(getFilesDir(), "diagnostic-timeline.txt").getAbsolutePath());
                nativeSetenv("PS3_FTRACE_MIN_US", "10");
                nativeSetenv("PS3_FTRACE_CAP", "500000");
            }
            if (getIntent().hasExtra("buzz_test_job_workers")) {
                int workers = getIntent().getIntExtra("buzz_test_job_workers", 0);
                if (getIntent().getIntExtra("buzz_test_seconds", 0) == 0 || workers < 1 || workers > 4)
                    throw new IllegalArgumentException("Worker diagnostic requires a bounded run and 1..4 workers");
                nativeSetenv("SPURS_JOB_LIST_WORKERS", Integer.toString(workers));
                nativeSetenv("BUZZ_ANDROID_JOB_WORKERS_EXPLICIT", "1");   // the CPU policy keeps it
                android.util.Log.i("Buzz", "Diagnostic job-list workers: " + workers);
            }
            if (getIntent().hasExtra("buzz_test_idle_ms")) {
                int idleMs = getIntent().getIntExtra("buzz_test_idle_ms", -1);
                if (getIntent().getIntExtra("buzz_test_seconds", 0) == 0 || idleMs < 0 || idleMs > 16)
                    throw new IllegalArgumentException("FIFO idle diagnostic requires a bounded run and 0..16 ms");
                nativeSetenv("BUZZ_GCM_IDLE_MS", Integer.toString(idleMs));
                android.util.Log.i("Buzz", "Diagnostic FIFO idle timeout: " + idleMs + " ms");
            }
            // Scripted buzzer presses: the shared virtual-buzzer mailbox, read
            // from files/test-input.txt ("<sequence>:<hex mask>\n"; write it
            // with run-as), so a bounded run can reach the studio unattended.
            if (getIntent().getBooleanExtra("buzz_test_input_file", false)) {
                if (getIntent().getIntExtra("buzz_test_seconds", 0) == 0)
                    throw new IllegalArgumentException("Input mailbox diagnostic requires a bounded run");
                File mailbox = new File(getFilesDir(), "test-input.txt");
                try (java.io.FileOutputStream out = new java.io.FileOutputStream(mailbox)) {
                    out.write("0:0\n".getBytes(java.nio.charset.StandardCharsets.US_ASCII));
                } catch (java.io.IOException error) {
                    throw new IllegalStateException("Cannot create the input mailbox", error);
                }
                nativeSetenv("BUZZ_TEST_INPUT_FILE", mailbox.getAbsolutePath());
            }
            // Further diagnostic environment, "NAME=value;NAME=value", applied
            // before the runtime caches its options (e.g. SPU_INTERP_STATS=1).
            String env = getIntent().getStringExtra("buzz_test_env");
            if (env != null && !env.isEmpty()) {
                if (getIntent().getIntExtra("buzz_test_seconds", 0) == 0)
                    throw new IllegalArgumentException("Diagnostic environment requires a bounded run");
                for (String pair : env.split(";")) {
                    int eq = pair.indexOf('=');
                    if (eq <= 0) throw new IllegalArgumentException("buzz_test_env expects NAME=value pairs");
                    nativeSetenv(pair.substring(0, eq), pair.substring(eq + 1));
                    android.util.Log.i("Buzz", "Diagnostic environment: " + pair);
                }
            }
            if (getIntent().getBooleanExtra("buzz_test_skip_intro", false)) {
                if (getIntent().getIntExtra("buzz_test_seconds", 0) == 0)
                    throw new IllegalArgumentException("Intro diagnostic requires a bounded run");
                nativeDiagnosticSkipIntro();
            }
            if (getIntent().hasExtra("buzz_test_audio_mode")) {
                int audioMode = getIntent().getIntExtra("buzz_test_audio_mode", -1);
                if (getIntent().getIntExtra("buzz_test_seconds", 0) == 0 || audioMode < 0 || audioMode > 2)
                    throw new IllegalArgumentException("Audio diagnostic mode requires a bounded run and mode 0..2");
                nativeDiagnosticAudioMode(audioMode);
            }
            int mask = getIntent().getIntExtra("buzz_test_cpu_mask", 0);
            if (mask != 0 && (getIntent().getIntExtra("buzz_test_seconds", 0) == 0 ||
                    !nativeDiagnosticCpuMask(mask)))
                throw new IllegalArgumentException("Diagnostic CPU mask requires a bounded run and available CPUs");
            if (getIntent().getBooleanExtra("buzz_test_pc_samples", false) &&
                    (getIntent().getIntExtra("buzz_test_seconds", 0) == 0 ||
                     !nativeDiagnosticSamples(new File(getFilesDir(), "diagnostic-pc-samples.bin").getAbsolutePath())))
                throw new IllegalArgumentException("Native sampling requires a bounded run and an unused profiler signal");
        }
        recovering = pending().exists();
        DriverStore drivers = new DriverStore(this);
        if (recovering) { drivers.select(""); pending().delete(); }
        String directory = null, library = null;
        DriverStore.Driver driver = drivers.find(drivers.selected());
        if (driver != null) try {
            directory = new File(drivers.root(), driver.id).getAbsolutePath() + "/";
            library = driver.library;
            pending().createNewFile();
            loadedDriver = driver.id;
        } catch (IOException error) {
            directory = null; library = null;
        } else drivers.select("");
        nativeConfigure(getApplicationInfo().nativeLibraryDir, directory, library,
            new File(getFilesDir(), "gpu-driver-status.txt").getAbsolutePath(), pending().getAbsolutePath());
    }
    @Override protected SDLSurface createSDLSurface(Context context) {
        return new SDLSurface(context) {
            @Override public void surfaceCreated(SurfaceHolder holder) {
                super.surfaceCreated(holder);
                surfaceAvailable = true; updateNativeVisibility();
            }
            @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                super.surfaceChanged(holder, format, width, height);
                surfaceAvailable = true; updateNativeVisibility();
            }
            @Override public void surfaceDestroyed(SurfaceHolder holder) {
                surfaceAvailable = false; updateNativeVisibility();
                super.surfaceDestroyed(holder);
            }
        };
    }
    @Override protected void onCreate(Bundle state) {
        armDiagnosticTimeout();
        super.onCreate(state);
        if (!nativeReady || mLayout == null) return;
        current = this;
        startTrace();
        if (nativeUsbHost(getPackageManager().hasSystemFeature("android.hardware.usb.host")))
            usb = new BuzzUsb(this);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        touchMode = touchModePreference(this);
        panel = new FrameLayout(this);
        mLayout.addView(panel, new android.view.ViewGroup.LayoutParams(-1, -1));
        loading = new android.widget.ProgressBar(this);
        loading.setIndeterminateTintList(android.content.res.ColorStateList.valueOf(Color.WHITE));
        loading.setVisibility(View.GONE);
        FrameLayout.LayoutParams spinner = new FrameLayout.LayoutParams(dp(36), dp(36), Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        spinner.bottomMargin = dp(24);
        panel.addView(loading, spinner);

        menuButton = button("☰", 0xaa20252d);
        menuButton.setTextSize(22);
        menuButton.setContentDescription("Open game menu");
        menuButton.setOnClickListener(v -> { release(); nativeMenu(); });
        FrameLayout.LayoutParams top = new FrameLayout.LayoutParams(dp(52), dp(52), Gravity.TOP | Gravity.LEFT);
        top.setMargins(dp(12), dp(10), 0, 0);
        panel.addView(menuButton, top);

        buzzer = new LinearLayout(this); buzzer.setOrientation(LinearLayout.VERTICAL);
        LinearLayout header = new LinearLayout(this);
        playerButton = button("P1", 0xcc20252d);
        playerButton.setContentDescription("Select buzzer player");
        playerButton.setOnClickListener(v -> choosePlayer());
        Button hide = button("▸", 0xcc20252d);
        hide.setContentDescription("Hide the on-screen buzzers");
        hide.setOnClickListener(v -> { collapsed = true; release(); applyControls(); });
        header.addView(playerButton, new LinearLayout.LayoutParams(dp(46), dp(36)));
        LinearLayout.LayoutParams hideSpace = new LinearLayout.LayoutParams(dp(26), dp(36));
        hideSpace.leftMargin = dp(4);
        header.addView(hide, hideSpace);
        buzzer.addView(header);
        int[] colors = {0xffd62c3a, 0xffffd043, 0xff39b967, 0xffff8e28, 0xff258de3};
        String[] labels = {"BUZZ", "Yellow", "Green", "Orange", "Blue"};
        // Physical handset order differs from the USB/router bit order.
        int[] handsetOrder = {0, 4, 3, 2, 1};
        for (int i : handsetOrder) {
            final int bit = 1 << i;
            Button b = buttons[i] = button(i == 0 ? "BUZZ" : "", colors[i]);
            b.setContentDescription(labels[i] + " buzzer button");
            b.setOnTouchListener((view, event) -> {
                switch (event.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        held |= bit; view.setAlpha(1); view.setPressed(true);
                        nativeButtons(player, held, false); return true;
                    case MotionEvent.ACTION_UP:
                        held &= ~bit; view.setAlpha(.78f); view.setPressed(false);
                        nativeButtons(player, held, false); view.performClick(); wake(); return true;
                    case MotionEvent.ACTION_CANCEL:
                        release(); return true;
                    default: return true;
                }
            });
            b.setAlpha(.78f);
            LinearLayout.LayoutParams row = new LinearLayout.LayoutParams(dp(76), dp(i == 0 ? 62 : 42));
            row.topMargin = dp(4); buzzer.addView(b, row);
        }
        FrameLayout.LayoutParams bottom = new FrameLayout.LayoutParams(-2, -2, Gravity.RIGHT | Gravity.BOTTOM);
        bottom.setMargins(0, 0, dp(12), dp(10)); panel.addView(buzzer, bottom);

        // Brings hidden buzzers back: a tab at the right edge.
        handle = button("◂ BUZZ", 0xaa20252d);
        handle.setTextSize(12);
        handle.setContentDescription("Show the on-screen buzzers");
        handle.setOnClickListener(v -> {
            collapsed = false;
            if (touchMode == TOUCH_OFF) setTouchModeOnUi(TOUCH_AUTO);
            awake = true;
            applyControls();
            scheduleSleep();
        });
        FrameLayout.LayoutParams edge = new FrameLayout.LayoutParams(dp(64), dp(44), Gravity.RIGHT | Gravity.BOTTOM);
        edge.setMargins(0, 0, 0, dp(24)); panel.addView(handle, edge);

        awake = true;
        applyControls();
        scheduleSleep();
        if (recovering) panel.post(() -> new AlertDialog.Builder(this).setTitle("GPU driver")
            .setMessage("The previous start with the selected GPU driver did not show a picture, so the system driver is used again. You can choose a driver in Settings > Graphics.")
            .setPositiveButton("OK", null).show());
    }

    // ---- on-screen controls ---------------------------------------------------
    // Hide when unused: any touch shows them, a few idle seconds or input from a
    // controller hides them again. The settings menu always hides them.
    static final int TOUCH_AUTO = 0, TOUCH_ALWAYS = 1, TOUCH_OFF = 2;
    private static final long IDLE_MS = 6000;
    private Button menuButton;
    private Button handle;
    private int touchMode;
    private boolean awake, collapsed;
    private final Runnable sleep = () -> { if (held == 0) { awake = false; applyControls(); } else scheduleSleep(); };
    private static int touchModePreference(Context context) {
        SharedPreferences preferences = context.getSharedPreferences("android", MODE_PRIVATE);
        if (!preferences.contains("touch_mode") && !preferences.getBoolean("touch", true)) return TOUCH_OFF;
        int mode = preferences.getInt("touch_mode", TOUCH_AUTO);
        return mode >= TOUCH_AUTO && mode <= TOUCH_OFF ? mode : TOUCH_AUTO;
    }
    private void setTouchModeOnUi(int mode) {
        touchMode = mode;
        preferences().edit().putInt("touch_mode", mode).remove("touch").apply();
        if (mode != TOUCH_OFF) collapsed = false;
        applyControls();
    }
    private void scheduleSleep() {
        if (panel == null) return;
        panel.removeCallbacks(sleep);
        if (touchMode != TOUCH_ALWAYS) panel.postDelayed(sleep, IDLE_MS);
    }
    private void wake() {
        if (panel == null || menuOpen) return;
        if (!awake) { awake = true; applyControls(); }
        scheduleSleep();
    }
    private void sleepNow() {
        if (panel == null || !awake || touchMode == TOUCH_ALWAYS) return;
        panel.removeCallbacks(sleep);
        release();
        awake = false; applyControls();
    }
    private void applyControls() {
        if (panel == null) return;
        boolean shown = !menuOpen && (awake || touchMode == TOUCH_ALWAYS);
        boolean pad = shown && touchMode != TOUCH_OFF && !collapsed;
        if (!pad && held != 0) release();
        fade(menuButton, shown);
        fade(buzzer, pad);
        fade(handle, shown && !pad);
    }
    private static void fade(View view, boolean visible) {
        if (view == null) return;
        view.animate().cancel();
        if (visible) {
            if (view.getVisibility() != View.VISIBLE) { view.setAlpha(0); view.setVisibility(View.VISIBLE); }
            view.animate().alpha(1).setDuration(150).start();
        } else if (view.getVisibility() == View.VISIBLE) {
            view.animate().alpha(0).setDuration(250).withEndAction(() -> view.setVisibility(View.GONE)).start();
        }
    }
    private static boolean controller(int source) {
        return (source & (android.view.InputDevice.SOURCE_GAMEPAD | android.view.InputDevice.SOURCE_JOYSTICK)) != 0 ||
               (source & android.view.InputDevice.SOURCE_DPAD) == android.view.InputDevice.SOURCE_DPAD;
    }
    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) wake();
        return super.dispatchTouchEvent(event);
    }
    @Override public boolean dispatchKeyEvent(android.view.KeyEvent event) {
        if (event.getKeyCode() != android.view.KeyEvent.KEYCODE_BACK && controller(event.getSource())) sleepNow();
        return super.dispatchKeyEvent(event);
    }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (controller(event.getSource()) && event.getActionMasked() == MotionEvent.ACTION_MOVE) {
            // Ignore stick noise: only a clear deflection counts as use.
            boolean moved = false;
            for (int axis : new int[] {MotionEvent.AXIS_X, MotionEvent.AXIS_Y, MotionEvent.AXIS_HAT_X, MotionEvent.AXIS_HAT_Y})
                moved |= Math.abs(event.getAxisValue(axis)) > .5f;
            if (moved) sleepNow();
        }
        return super.dispatchGenericMotionEvent(event);
    }

    // ---- called by the native settings menu (port/android_ui.cpp) ------------
    private static volatile BuzzActivity current;
    private static volatile int revision;
    private static volatile String loadedDriver = "";
    static int uiRevision() { return revision; }
    static String gpuDrivers() {
        BuzzActivity activity = current;
        if (activity == null) return "";
        DriverStore store = new DriverStore(activity);
        String selected = store.find(store.selected()) != null ? store.selected() : "";
        StringBuilder text = new StringBuilder(selected).append('\n').append(loadedDriver).append('\n');
        text.append('\t').append("System driver").append('\n');
        for (DriverStore.Driver driver : store.list())
            text.append(driver.id).append('\t').append(driver.label().replace('\n', ' ').replace('\t', ' ')).append('\n');
        return text.toString();
    }
    static void selectGpuDriver(String id) {
        BuzzActivity activity = current;
        if (activity == null) return;
        new DriverStore(activity).select(id);
        revision++;
    }
    static void installGpuDriver() {
        BuzzActivity activity = current;
        if (activity != null) activity.runOnUiThread(() -> activity.startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
            .putExtra(android.provider.DocumentsContract.EXTRA_INITIAL_URI,
                android.net.Uri.parse("content://com.android.externalstorage.documents/document/primary%3ADownload")), IMPORT_DRIVER));
    }
    static boolean removeGpuDriver(String id) {
        BuzzActivity activity = current;
        if (activity == null || id == null || id.isEmpty() || id.equals(loadedDriver)) return false;
        boolean removed = new DriverStore(activity).remove(id);
        revision++;
        return removed;
    }
    static void restartGame() {
        BuzzActivity activity = current;
        if (activity == null) return;
        activity.runOnUiThread(() -> {
            activity.startActivity(new Intent(activity, RestartActivity.class)
                .putExtra(RestartActivity.EXTRA_PID, Process.myPid())
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION));
            activity.finishAndRemoveTask();
            activity.panel.postDelayed(() -> Process.killProcess(Process.myPid()), 300);
        });
    }
    static int touchMode() { BuzzActivity activity = current; return activity == null ? TOUCH_AUTO : activity.touchMode; }
    static void setTouchMode(int mode) {
        BuzzActivity activity = current;
        if (activity != null && mode >= TOUCH_AUTO && mode <= TOUCH_OFF) activity.runOnUiThread(() -> activity.setTouchModeOnUi(mode));
    }
    static void menuVisible(boolean open) {
        BuzzActivity activity = current;
        if (activity != null) activity.runOnUiThread(() -> {
            activity.menuOpen = open;
            if (open) activity.release();
            activity.awake = false;
            activity.applyControls();
        });
    }

    private int dp(int value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    private Button button(String text, int color) {
        Button b = new Button(this); b.setText(text); b.setTextColor(Color.WHITE);
        b.setTextSize(13); b.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        b.setPadding(0, 0, 0, 0); b.setMinWidth(0); b.setMinHeight(0); b.setAllCaps(false);
        GradientDrawable background = new GradientDrawable(); background.setColor(color);
        background.setCornerRadius(dp(14)); background.setStroke(dp(1), 0x88ffffff);
        b.setBackground(background); return b;
    }
    private void release() {
        held = 0;
        if (nativeReady) nativeButtons(player, 0, true);
        for (Button b : buttons) if (b != null) { b.setAlpha(.78f); b.setPressed(false); }
        // A neutral state re-arms the input gate without carrying old taps.
        if (nativeReady) nativeButtons(player, 0, false);
    }
    private void choosePlayer() {
        release();
        int count = Math.max(1, Math.min(8, nativePlayers()));
        String[] names = new String[count];
        for (int i = 0; i < count; i++) names[i] = "Player " + (i + 1);
        new AlertDialog.Builder(this).setTitle("On-screen buzzer").setSingleChoiceItems(names, player, (dialog, which) -> {
            release(); player = which; playerButton.setText("P" + (player + 1)); dialog.dismiss();
        }).show();
    }
    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != IMPORT_DRIVER || result != RESULT_OK || data == null || data.getData() == null) return;
        final android.net.Uri uri = data.getData();
        Toast.makeText(this, "Installing driver…", Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            try (InputStream input = getContentResolver().openInputStream(uri)) {
                if (input == null) throw new IOException("Cannot open file");
                DriverStore store = new DriverStore(this);
                DriverStore.Driver driver = store.install(input);
                store.select(driver.id);
                revision++;
                runOnUiThread(() -> Toast.makeText(this, driver.label() + " installed. It is used after restarting the game.", Toast.LENGTH_LONG).show());
            } catch (Exception error) {
                revision++;
                runOnUiThread(() -> new AlertDialog.Builder(this).setTitle("Cannot install driver")
                    .setMessage(String.valueOf(error.getMessage())).setPositiveButton("OK", null).show());
            }
        }, "DriverImport").start();
    }
    @Override protected void onDestroy() {
        sampler.shutdownNow();
        if (panel != null) panel.removeCallbacks(checkLoading);
        if (current == this) current = null;
        if (usb != null) { usb.close(); usb = null; }
        super.onDestroy();
    }
    @Override protected void onPause() {
        if (usb != null) usb.pause();
        activityResumed = false;
        if (panel != null) {
            panel.removeCallbacks(checkLoading);
            progress.update(0, 0);
            loading.setVisibility(View.GONE);
        }
        updateNativeVisibility();
        release(); super.onPause();
    }
    @Override protected void onResume() {
        super.onResume();
        if (usb != null) usb.resume();
        activityResumed = true;
        if (panel != null && !progress.finished) panel.post(checkLoading);
        windowFocused = hasWindowFocus();
        updateNativeVisibility();
    }
    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        windowFocused = focus;
        updateNativeVisibility();
        if (!focus) release();
        else getWindow().getDecorView().setSystemUiVisibility(5894);
    }
    @Override public void onBackPressed() { if (nativeReady) { release(); nativeMenu(); } else super.onBackPressed(); }
}
