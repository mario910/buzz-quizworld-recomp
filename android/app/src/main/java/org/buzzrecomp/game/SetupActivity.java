package org.buzzrecomp.game;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import org.json.JSONObject;
import java.io.File;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;

/**
 * Launcher of split builds, the Android counterpart of BuzzSetup:
 *  1. "Prepare from disc": the user picks their disc image and PS3 firmware;
 *     PrepareService runs BuzzPrepare --prepare-android, which writes
 *     files/workspace (generated sources) and files/runtime (game data).
 *  2. "Build game": ModuleBuilder compiles the workspace into the game module.
 *  3. "Play" starts BuzzActivity; with a current module the app starts there.
 *
 * Debug builds accept unattended runs:
 *   --es buzz_prepare_game PATH --es buzz_prepare_firmware PATH  (prepare, then build)
 *   --ez buzz_setup_build true                                    (build only)
 */
public class SetupActivity extends Activity {
    private static final int PICK_DISC = 1, PICK_FIRMWARE = 2;
    private static ModuleBuilder running;    // one build per process
    private TextView status, detail;
    private ProgressBar progress;
    private Button prepare, build, play;
    private final StringBuilder log = new StringBuilder();
    private final Handler handler = new Handler(Looper.getMainLooper());
    private Uri disc;
    private boolean preparing, buildAfterPrepare;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        boolean debuggable = (getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        Intent intent = getIntent();
        boolean autoBuild = debuggable && intent.getBooleanExtra("buzz_setup_build", false);
        String autoGame = debuggable ? intent.getStringExtra("buzz_prepare_game") : null;
        String autoFirmware = debuggable ? intent.getStringExtra("buzz_prepare_firmware") : null;
        if (!autoBuild && autoGame == null && running == null && ModuleBuilder.currentModule(this) != null
                && !intent.getBooleanExtra("buzz_setup", false)) {
            startGame();
            return;
        }
        int pad = (int) (24 * getResources().getDisplayMetrics().density);
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(pad, pad, pad, pad);
        column.setBackgroundColor(Color.rgb(18, 18, 24));
        TextView title = new TextView(this);
        title.setText("Buzz! Quiz World setup");
        title.setTextSize(26);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setTextColor(Color.rgb(255, 204, 0));
        column.addView(title);
        status = new TextView(this);
        status.setTextSize(18);
        status.setTextColor(Color.WHITE);
        status.setPadding(0, pad / 2, 0, pad / 2);
        column.addView(status);
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setVisibility(View.GONE);
        column.addView(progress, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        LinearLayout buttons = new LinearLayout(this);
        buttons.setGravity(Gravity.START);
        prepare = new Button(this);
        prepare.setText("Prepare from disc");
        prepare.setOnClickListener(v -> pick(PICK_DISC, "Choose your Buzz! Quiz World disc image (ISO)"));
        build = new Button(this);
        build.setText("Build game");
        build.setOnClickListener(v -> startBuild());
        play = new Button(this);
        play.setText("Play");
        play.setOnClickListener(v -> startGame());
        buttons.addView(prepare);
        buttons.addView(build);
        buttons.addView(play);
        column.addView(buttons);
        detail = new TextView(this);
        detail.setTextColor(Color.LTGRAY);
        detail.setTypeface(Typeface.MONOSPACE);
        detail.setTextSize(12);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(detail);
        column.addView(scroll, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1));
        setContentView(column);
        refresh();
        if (autoGame != null && autoFirmware != null) startPrepare(autoGame, autoFirmware, null, true);
        else if (autoBuild) startBuild();
    }

    private void refresh() {
        JSONObject module = ModuleBuilder.currentModule(this);
        File generation = new File(ModuleBuilder.workspaceDir(this), "analysis/game-generation.json");
        if (running != null || preparing) {
            prepare.setEnabled(false);
            build.setEnabled(false);
            play.setEnabled(false);
            return;
        }
        prepare.setEnabled(true);
        play.setEnabled(module != null);
        build.setEnabled(generation.isFile());
        if (module != null) status.setText("Ready: " + module.optString("family") + ".");
        else if (generation.isFile()) status.setText("The game is prepared. Build it for this app version (about 8 minutes).");
        else status.setText("Prepare your copy of the game: choose your disc image and the PS3 firmware (PS3UPDAT.PUP).");
    }

    private void append(String line) {
        log.append(line).append('\n');
        detail.setText(log);
    }

    private void pick(int request, String prompt) {
        status.setText(prompt);
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, request);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) { refresh(); return; }
        try {
            getContentResolver().takePersistableUriPermission(data.getData(), Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException ignored) { }
        if (request == PICK_DISC) {
            disc = data.getData();
            pick(PICK_FIRMWARE, "Choose the PS3 firmware file (PS3UPDAT.PUP)");
        } else if (request == PICK_FIRMWARE && disc != null) {
            startPrepare("@0", "@1", new String[] {disc.toString(), data.getData().toString()}, true);
        }
    }

    // --- Preparation (BuzzPrepare in PrepareService) -------------------------

    private File prepareRoot() { return new File(getFilesDir(), "prepare"); }

    private void startPrepare(String game, String firmware, String[] uris, boolean thenBuild) {
        if (preparing || running != null) return;
        preparing = true;
        buildAfterPrepare = thenBuild;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        progress.setVisibility(View.VISIBLE);
        progress.setIndeterminate(true);
        status.setText("Preparing the game from your disc (this takes a while)");
        refresh();
        new Thread(() -> {
            try {
                // BuzzPrepare reads the repository's port sources from the module kit.
                File kit = new ModuleBuilder(this, new ModuleBuilder.Listener() {
                    @Override public void stage(String text) { runOnUiThread(() -> append(text)); }
                    @Override public void progress(int done, int total) { }
                    @Override public void log(String line) { }
                }).kit();
                // Each preparation starts clean: the session's files move into the runtime.
                File root = prepareRoot();
                deleteTree(root);
                root.mkdirs();
                File logFile = new File(getFilesDir(), "prepare.log"), statusFile = new File(getFilesDir(), "prepare.status");
                logFile.delete();
                statusFile.delete();
                Intent service = new Intent(this, PrepareService.class)
                    .putExtra("args", new String[] {"--prepare-android", root.getAbsolutePath(), "--game", game,
                        "--firmware", firmware, "--port-sources", new File(kit, "src/port").getAbsolutePath()})
                    .putExtra("uris", uris)
                    .putExtra("log", logFile.getAbsolutePath())
                    .putExtra("status", statusFile.getAbsolutePath());
                if (uris != null) service.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                runOnUiThread(() -> { startService(service); poll(logFile, statusFile, 0); });
            } catch (Exception error) {
                runOnUiThread(() -> finishPrepare("Preparation stopped: " + error.getMessage()));
            }
        }, "BuzzPrepareStart").start();
    }

    private void poll(File logFile, File statusFile, long offset) {
        long next = offset;
        try (RandomAccessFile file = new RandomAccessFile(logFile, "r")) {
            if (file.length() > offset) {
                byte[] bytes = new byte[(int) Math.min(file.length() - offset, 1 << 16)];
                file.seek(offset);
                file.readFully(bytes);
                next = offset + bytes.length;
                String text = new String(bytes, StandardCharsets.UTF_8).trim();
                if (!text.isEmpty()) {
                    for (String line : text.split("\n")) android.util.Log.i("BuzzPrepare", line);
                    append(text);
                    String[] lines = text.split("\n");
                    status.setText(lines[lines.length - 1]);
                }
            }
        } catch (Exception ignored) { }
        if (statusFile.isFile()) {
            String code = "";
            try { code = ModuleBuilder.read(statusFile).trim(); } catch (Exception ignored) { }
            if (next == offset) { publishPrepared(code); return; }
        }
        final long position = next;
        handler.postDelayed(() -> poll(logFile, statusFile, position), 1000);
    }

    private void publishPrepared(String code) {
        File root = prepareRoot();
        File workspace = new File(root, "workspace"), runtime = new File(root, "runtime");
        if (!"0".equals(code) || !workspace.isDirectory() || !runtime.isDirectory()) {
            finishPrepare("Preparation stopped (code " + code + "). See the log above.");
            return;
        }
        File oldWorkspace = ModuleBuilder.workspaceDir(this), oldRuntime = new File(getFilesDir(), "runtime");
        deleteTree(oldWorkspace);
        deleteTree(oldRuntime);
        if (!workspace.renameTo(oldWorkspace) || !runtime.renameTo(oldRuntime)) {
            finishPrepare("Could not install the prepared game.");
            return;
        }
        new File(ModuleBuilder.gameDir(this), "module.json").delete();   // the old module is for another workspace
        finishPrepare("The game is prepared.");
        if (buildAfterPrepare) startBuild();
    }

    private void finishPrepare(String message) {
        preparing = false;
        android.util.Log.i("BuzzPrepare", message);
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        progress.setVisibility(View.GONE);
        append(message);
        refresh();
        status.setText(message);
    }

    private static void deleteTree(File file) {
        File[] children = file.listFiles();
        if (children != null) for (File child : children) deleteTree(child);
        file.delete();
    }

    // --- Module build ---------------------------------------------------------

    private void startBuild() {
        if (running != null || preparing) return;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        progress.setVisibility(View.VISIBLE);
        progress.setIndeterminate(true);
        ModuleBuilder builder = new ModuleBuilder(this, new ModuleBuilder.Listener() {
            @Override public void stage(String text) { runOnUiThread(() -> { status.setText(text); append(text); }); }
            @Override public void progress(int done, int total) {
                runOnUiThread(() -> { progress.setIndeterminate(false); progress.setMax(total); progress.setProgress(done); });
            }
            @Override public void log(String line) {
                android.util.Log.i("BuzzSetup", line);
                runOnUiThread(() -> append(line));
            }
        });
        running = builder;
        refresh();
        new Thread(() -> {
            String result;
            try {
                JSONObject module = builder.build(ModuleBuilder.workspaceDir(this));
                result = "Built " + module.optString("family") + ".";
            } catch (Exception error) {
                result = "Build failed: " + error.getMessage();
            }
            final String message = result;
            android.util.Log.i("BuzzSetup", message);
            runOnUiThread(() -> {
                running = null;
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                progress.setVisibility(View.GONE);
                append(message);
                refresh();
                if (message.startsWith("Built")) status.setText(message + " Tap Play.");
            });
        }, "BuzzModuleBuild").start();
    }

    private void startGame() {
        startActivity(new Intent(this, BuzzActivity.class));
        finish();
    }
}
