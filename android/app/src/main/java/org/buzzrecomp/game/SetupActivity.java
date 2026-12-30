package org.buzzrecomp.game;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.OpenableColumns;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import org.json.JSONObject;
import java.io.File;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The app's home screen, the Android counterpart of BuzzSetup:
 *  1. "Prepare from disc": the user picks their disc image and PS3 firmware;
 *     PrepareService runs BuzzPrepare --prepare-android, which writes
 *     files/workspace (generated sources) and files/runtime (game data).
 *  2. "Build game": ModuleBuilder compiles the workspace into the game module.
 *  3. "Play" starts BuzzActivity.
 * It also installs and removes question packs (PackStore); there is no
 * Question Studio on the phone.
 *
 * Debug builds accept unattended runs:
 *   --es buzz_prepare_game PATH --es buzz_prepare_firmware PATH  (prepare, then build)
 *   --ez buzz_setup_build true                                    (build only)
 *   --ez buzz_play true                                           (start the game if it is built)
 */
public class SetupActivity extends Activity {
    private static final int PICK_DISC = 1, PICK_FIRMWARE = 2, PICK_PACK = 3;
    private static final int YELLOW = 0xffffcc00, CARD = 0xff1c1c29, TEXT_DIM = 0xffa8a8bc;
    private static ModuleBuilder running;    // one build per process
    private TextView headline, version, stepPrepare, stepBuild, stage, elapsed, detail, packTitle, packHint;
    private ProgressBar progress;
    private View progressBox;
    private ScrollView logScroll;
    private Button primary, prepareAgain, rebuild, logToggle, copyTrace, installPack;
    private LinearLayout packList;
    private final StringBuilder log = new StringBuilder();
    private final Handler handler = new Handler(Looper.getMainLooper());
    private Uri disc;
    private boolean preparing, buildAfterPrepare, packBusy;
    private long started;
    private PackStore packs;
    private final ArrayDeque<Uri> packQueue = new ArrayDeque<>();

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        packs = new PackStore(this);
        boolean debuggable = (getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        Intent intent = getIntent();
        boolean autoBuild = debuggable && intent.getBooleanExtra("buzz_setup_build", false);
        String autoGame = debuggable ? intent.getStringExtra("buzz_prepare_game") : null;
        String autoFirmware = debuggable ? intent.getStringExtra("buzz_prepare_firmware") : null;
        if (debuggable && intent.getBooleanExtra("buzz_play", false) && running == null && ModuleBuilder.currentModule(this) != null) {
            startGame();
            return;
        }
        setContentView(insideSystemBars(layout()));
        refresh();
        if (autoGame != null && autoFirmware != null) startPrepare(autoGame, autoFirmware, null, true);
        else if (autoBuild) startBuild();
    }

    @Override protected void onResume() {
        super.onResume();
        if (primary != null) { refresh(); primary.requestFocus(); }
    }

    // --- Layout ---------------------------------------------------------------

    /** Android 15 draws apps edge to edge: keep the launcher clear of the system bars and the camera hole. */
    private View insideSystemBars(View content) {
        android.widget.FrameLayout frame = new android.widget.FrameLayout(this);
        frame.setBackground(content.getBackground());
        frame.addView(content);
        frame.setOnApplyWindowInsetsListener((view, insets) -> {
            android.view.DisplayCutout cutout = insets.getDisplayCutout();
            view.setPadding(
                Math.max(insets.getSystemWindowInsetLeft(), cutout == null ? 0 : cutout.getSafeInsetLeft()),
                Math.max(insets.getSystemWindowInsetTop(), cutout == null ? 0 : cutout.getSafeInsetTop()),
                Math.max(insets.getSystemWindowInsetRight(), cutout == null ? 0 : cutout.getSafeInsetRight()),
                Math.max(insets.getSystemWindowInsetBottom(), cutout == null ? 0 : cutout.getSafeInsetBottom()));
            return insets.consumeSystemWindowInsets();
        });
        return frame;
    }

    private int dp(float value) { return Math.round(value * getResources().getDisplayMetrics().density); }

    private TextView text(float size, int color, boolean bold) {
        TextView view = new TextView(this);
        view.setTextSize(size);
        view.setTextColor(color);
        if (bold) view.setTypeface(Typeface.DEFAULT_BOLD);
        return view;
    }

    private GradientDrawable shape(int color, float radius, int stroke) {
        GradientDrawable background = new GradientDrawable();
        background.setColor(color);
        background.setCornerRadius(dp(radius));
        if (stroke != 0) background.setStroke(dp(2), stroke);
        return background;
    }

    private Button button(String label, boolean main) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextSize(main ? 18 : 14);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setTextColor(new android.content.res.ColorStateList(
            new int[][] {{-android.R.attr.state_enabled}, {}},
            new int[] {main ? 0xff2a2410 : 0xff6c6c84, main ? Color.BLACK : Color.WHITE}));
        b.setPadding(dp(18), 0, dp(18), 0);
        b.setMinHeight(0);
        b.setMinimumHeight(0);
        // Focus ring for the device's d-pad / controller navigation.
        android.graphics.drawable.StateListDrawable states = new android.graphics.drawable.StateListDrawable();
        int color = main ? YELLOW : 0xff2e2e44;
        states.addState(new int[] {-android.R.attr.state_enabled}, shape(main ? 0xff6b5a1a : 0xff25253a, 12, 0));
        states.addState(new int[] {android.R.attr.state_pressed}, shape(main ? 0xffffe066 : 0xff45456a, 12, 0));
        states.addState(new int[] {android.R.attr.state_focused}, shape(color, 12, Color.WHITE));
        states.addState(new int[] {}, shape(color, 12, 0));
        b.setBackground(states);
        b.setStateListAnimator(null);
        return b;
    }

    private LinearLayout card() {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setBackground(shape(CARD, 18, 0));
        card.setPadding(dp(18), dp(16), dp(18), dp(16));
        return card;
    }

    private View layout() {
        LinearLayout root = new LinearLayout(this);
        root.setBackgroundColor(0xff101018);
        root.setPadding(dp(20), dp(16), dp(20), dp(16));

        // Left: the game, its state and the one next action.
        LinearLayout left = new LinearLayout(this);
        left.setOrientation(LinearLayout.VERTICAL);
        TextView title = text(26, YELLOW, true);
        title.setText("Buzz! Quiz World");
        left.addView(title);
        version = text(14, TEXT_DIM, false);
        left.addView(version);

        LinearLayout status = card();
        headline = text(19, Color.WHITE, true);
        status.addView(headline);
        stepPrepare = text(15, Color.WHITE, false);
        stepPrepare.setPadding(0, dp(10), 0, 0);
        status.addView(stepPrepare);
        stepBuild = text(15, Color.WHITE, false);
        stepBuild.setPadding(0, dp(4), 0, 0);
        status.addView(stepBuild);

        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(0, dp(12), 0, 0);
        LinearLayout stageRow = new LinearLayout(this);
        stage = text(14, TEXT_DIM, false);
        stage.setSingleLine(true);
        stage.setEllipsize(TextUtils.TruncateAt.END);
        stageRow.addView(stage, new LinearLayout.LayoutParams(0, -2, 1));
        elapsed = text(14, TEXT_DIM, false);
        stageRow.addView(elapsed);
        box.addView(stageRow);
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setProgressTintList(android.content.res.ColorStateList.valueOf(YELLOW));
        box.addView(progress, new LinearLayout.LayoutParams(-1, dp(12)));
        progressBox = box;
        status.addView(box);

        LinearLayout actions = new LinearLayout(this);
        actions.setGravity(Gravity.CENTER_VERTICAL);
        actions.setPadding(0, dp(14), 0, 0);
        primary = button("Play", true);
        primary.setOnClickListener(v -> primaryAction());
        actions.addView(primary, new LinearLayout.LayoutParams(-2, dp(56)));
        prepareAgain = button("Prepare again…", false);
        prepareAgain.setOnClickListener(v -> new AlertDialog.Builder(this).setTitle("Prepare the game again?")
            .setMessage("Use this for another disc or game version. Your saves, settings and question packs are kept. It takes about 15 minutes, then the game is built again.")
            .setPositiveButton("Choose disc", (d, w) -> pickDisc()).setNegativeButton("Cancel", null).show());
        rebuild = button("Rebuild", false);
        rebuild.setOnClickListener(v -> startBuild());
        LinearLayout.LayoutParams small = new LinearLayout.LayoutParams(-2, dp(46));
        small.leftMargin = dp(10);
        actions.addView(prepareAgain, small);
        LinearLayout.LayoutParams small2 = new LinearLayout.LayoutParams(-2, dp(46));
        small2.leftMargin = dp(10);
        actions.addView(rebuild, small2);
        status.addView(actions);
        LinearLayout.LayoutParams statusSpace = new LinearLayout.LayoutParams(-1, -2);
        statusSpace.topMargin = dp(12);
        left.addView(status, statusSpace);

        logToggle = button("Show details", false);
        logToggle.setTextSize(13);
        logToggle.setOnClickListener(v -> showLog(logScroll.getVisibility() != View.VISIBLE));
        LinearLayout details = new LinearLayout(this);
        details.addView(logToggle, new LinearLayout.LayoutParams(-2, dp(40)));
        copyTrace = button(getString(android.R.string.copy) + " BuzzVK", false);
        copyTrace.setTextSize(13);
        copyTrace.setVisibility(View.GONE);
        copyTrace.setOnClickListener(v -> {
            String trace = StartupTrace.details(getFilesDir());
            if (!trace.isEmpty()) getSystemService(android.content.ClipboardManager.class)
                .setPrimaryClip(android.content.ClipData.newPlainText("BuzzVK", trace));
        });
        LinearLayout.LayoutParams copy = new LinearLayout.LayoutParams(-2, dp(40));
        copy.leftMargin = dp(8);
        details.addView(copyTrace, copy);
        LinearLayout.LayoutParams toggle = new LinearLayout.LayoutParams(-1, -2);
        toggle.topMargin = dp(10);
        left.addView(details, toggle);
        detail = text(11, 0xffc8c8d8, false);
        detail.setTypeface(Typeface.MONOSPACE);
        detail.setTextIsSelectable(true);
        logScroll = new ScrollView(this);
        logScroll.setBackground(shape(0xff0a0a10, 10, 0));
        logScroll.setPadding(dp(10), dp(8), dp(10), dp(8));
        logScroll.addView(detail);
        logScroll.setVisibility(View.GONE);
        LinearLayout.LayoutParams logSpace = new LinearLayout.LayoutParams(-1, 0, 1);
        logSpace.topMargin = dp(8);
        left.addView(logScroll, logSpace);
        root.addView(left, new LinearLayout.LayoutParams(0, -1, 1.15f));

        // Right: question packs.
        LinearLayout right = card();
        packTitle = text(18, Color.WHITE, true);
        packTitle.setText("Question packs");
        right.addView(packTitle);
        packHint = text(13, TEXT_DIM, false);
        packHint.setPadding(0, dp(4), 0, dp(8));
        right.addView(packHint);
        ScrollView packScroll = new ScrollView(this);
        packList = new LinearLayout(this);
        packList.setOrientation(LinearLayout.VERTICAL);
        packScroll.addView(packList);
        right.addView(packScroll, new LinearLayout.LayoutParams(-1, 0, 1));
        installPack = button("Install pack…", false);
        installPack.setOnClickListener(v -> pickPacks());
        LinearLayout.LayoutParams install = new LinearLayout.LayoutParams(-1, dp(48));
        install.topMargin = dp(8);
        right.addView(installPack, install);
        LinearLayout.LayoutParams rightSpace = new LinearLayout.LayoutParams(0, -1, 1);
        rightSpace.leftMargin = dp(20);
        root.addView(right, rightSpace);
        return root;
    }

    private void showLog(boolean show) {
        String trace = show ? StartupTrace.details(getFilesDir()) : "";
        copyTrace.setVisibility(trace.isEmpty() ? View.GONE : View.VISIBLE);
        if (show) detail.setText(log.toString() + trace);
        logScroll.setVisibility(show ? View.VISIBLE : View.GONE);
        logToggle.setText(show ? "Hide details" : "Show details");
        if (show) logScroll.post(() -> logScroll.fullScroll(View.FOCUS_DOWN));
    }

    // --- State ------------------------------------------------------------------

    private boolean busy() { return running != null || preparing || packBusy; }
    private boolean prepared() { return new File(ModuleBuilder.workspaceDir(this), "analysis/game-generation.json").isFile(); }

    private static String familyName(String family) {
        switch (family) {
            case "quizworld-eu100": return "Europe, version 1.00";
            case "quizworld-us100": return "USA, version 1.00";
            case "quizworld-102-verified": return "Europe, version 1.02";
            default: return family;
        }
    }

    private String preparedFamily() {
        try {
            File generation = new File(ModuleBuilder.workspaceDir(this), "analysis/game-generation.json");
            return new JSONObject(ModuleBuilder.read(generation)).optString("family", "");
        } catch (Exception error) { return ""; }
    }

    private void refresh() {
        if (primary == null) return;
        JSONObject module = ModuleBuilder.currentModule(this);
        boolean prepared = prepared(), working = running != null || preparing;
        String family = module != null ? module.optString("family") : preparedFamily();
        version.setText(family.isEmpty() ? "Your own copy of the game, on this device" : familyName(family));
        stepPrepare.setText(prepared ? "✓  Game files prepared from your disc"
                                     : "1   Prepare the game files from your disc and the PS3 firmware (about 15 min)");
        stepPrepare.setTextColor(prepared ? 0xff7fdc8f : Color.WHITE);
        stepBuild.setText(module != null ? "✓  Built for this app version"
                                         : "2   Build the game for this app version (about 7 min)");
        stepBuild.setTextColor(module != null ? 0xff7fdc8f : prepared ? Color.WHITE : TEXT_DIM);
        progressBox.setVisibility(working ? View.VISIBLE : View.GONE);
        if (working) {
            primary.setText(preparing ? "Preparing…" : "Building…");
            headline.setText(preparing ? "Preparing the game files" : "Building the game");
        } else if (module != null) {
            primary.setText("Play");
            headline.setText("Ready to play");
        } else if (prepared) {
            primary.setText("Build game");
            headline.setText("One more step: build the game");
        } else {
            primary.setText("Prepare from disc…");
            headline.setText("Set up your copy of the game");
        }
        primary.setEnabled(!busy());
        prepareAgain.setVisibility(prepared && !working ? View.VISIBLE : View.GONE);
        prepareAgain.setEnabled(!busy());
        rebuild.setVisibility(module != null && !working ? View.VISIBLE : View.GONE);
        rebuild.setEnabled(!busy());
        logToggle.setVisibility(log.length() > 0 || StartupTrace.available(getFilesDir()) ? View.VISIBLE : View.GONE);
        if (logScroll.getVisibility() == View.VISIBLE && !working) showLog(true);
        refreshPacks();
    }

    private void primaryAction() {
        if (busy()) return;
        if (ModuleBuilder.currentModule(this) != null) startGame();
        else if (prepared()) startBuild();
        else pickDisc();
    }

    private void append(String line) {
        log.append(line).append('\n');
        if (log.length() > 200_000) log.delete(0, log.length() - 150_000);
        detail.setText(log);
        if (logToggle.getVisibility() != View.VISIBLE) logToggle.setVisibility(View.VISIBLE);
        if (logScroll.getVisibility() == View.VISIBLE) logScroll.post(() -> logScroll.fullScroll(View.FOCUS_DOWN));
    }

    private final Runnable ticker = new Runnable() {
        @Override public void run() {
            if (running == null && !preparing) { elapsed.setText(""); return; }
            long seconds = (SystemClock.elapsedRealtime() - started) / 1000;
            elapsed.setText(String.format(Locale.ROOT, "%d:%02d", seconds / 60, seconds % 60));
            handler.postDelayed(this, 1000);
        }
    };

    private void beginWork() {
        started = SystemClock.elapsedRealtime();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        progress.setIndeterminate(true);
        stage.setText("Starting…");
        handler.removeCallbacks(ticker);
        handler.post(ticker);
    }

    private void endWork(String message) {
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        append(message);
        refresh();
        headline.setText(message);
    }

    // --- Pickers ------------------------------------------------------------------

    private void pickDisc() { pick(PICK_DISC, false); }

    private void pick(int request, boolean multiple) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        if (multiple) intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        // The picker covers the launcher, so say what to choose on top of it as well.
        String hint = request == PICK_DISC ? "Choose your Buzz! Quiz World disc image (.iso)"
            : request == PICK_FIRMWARE ? "Now choose the PS3 firmware file (PS3UPDAT.PUP)" : null;
        if (hint != null) {
            headline.setText(hint);
            android.widget.Toast.makeText(this, hint, android.widget.Toast.LENGTH_LONG).show();
        }
        startActivityForResult(intent, request);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null) { refresh(); return; }
        if (request == PICK_PACK) {
            if (data.getClipData() != null)
                for (int i = 0; i < data.getClipData().getItemCount(); i++) packQueue.add(data.getClipData().getItemAt(i).getUri());
            else if (data.getData() != null) packQueue.add(data.getData());
            nextPack();
            return;
        }
        if (data.getData() == null) { refresh(); return; }
        try {
            getContentResolver().takePersistableUriPermission(data.getData(), Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException ignored) { }
        if (request == PICK_DISC) {
            disc = data.getData();
            pick(PICK_FIRMWARE, false);
        } else if (request == PICK_FIRMWARE && disc != null) {
            startPrepare("@0", "@1", new String[] {disc.toString(), data.getData().toString()}, true);
        }
    }

    // --- Preparation (BuzzPrepare in PrepareService) -------------------------

    private File prepareRoot() { return new File(getFilesDir(), "prepare"); }
    private static final Pattern COUNT = Pattern.compile("^(ISO|Firmware): (\\d+)/(\\d+) ");

    private void startPrepare(String game, String firmware, String[] uris, boolean thenBuild) {
        if (busy()) return;
        preparing = true;
        buildAfterPrepare = thenBuild;
        beginWork();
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
                    for (String line : text.split("\n")) {
                        android.util.Log.i("BuzzPrepare", line);
                        showPrepareLine(line.trim());
                    }
                    append(text);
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

    // The log's stage lines, as a readable step with a bar where counts exist.
    private void showPrepareLine(String line) {
        if (line.isEmpty() || line.startsWith("{") || line.startsWith("\"") || line.startsWith("}") || line.startsWith("]")) return;
        Matcher count = COUNT.matcher(line);
        if (count.find()) {
            progress.setIndeterminate(false);
            progress.setMax(Integer.parseInt(count.group(3)));
            progress.setProgress(Integer.parseInt(count.group(2)));
            stage.setText(count.group(1).equals("ISO") ? "Copying the game files from the disc image" : "Installing the PS3 firmware files");
            return;
        }
        progress.setIndeterminate(true);
        if (line.startsWith("Checking input")) stage.setText("Checking the disc image and firmware (a few minutes)");
        else if (line.startsWith("Preparing: prepare executable")) stage.setText("Decrypting the game executable");
        else if (line.startsWith("Downloading")) stage.setText("Downloading the shared PS3 system keys");
        else if (line.startsWith("Generat") || line.startsWith("Bind")) stage.setText("Converting the game code: " + line);
        else if (line.startsWith("Assembling")) stage.setText("Assembling the game data");
        else if (!line.startsWith("Ready:")) stage.setText(line);
    }

    private void publishPrepared(String code) {
        File root = prepareRoot();
        File workspace = new File(root, "workspace"), runtime = new File(root, "runtime");
        if (!"0".equals(code) || !workspace.isDirectory() || !runtime.isDirectory()) {
            finishPrepare("Preparation stopped (code " + code + "). Show details for the reason.");
            return;
        }
        File oldWorkspace = ModuleBuilder.workspaceDir(this), oldRuntime = new File(getFilesDir(), "runtime");
        File previous = new File(getFilesDir(), "runtime.previous");
        deleteTree(previous);
        deleteTree(oldWorkspace);
        if (oldRuntime.exists() && !oldRuntime.renameTo(previous)) deleteTree(oldRuntime);
        if (!workspace.renameTo(oldWorkspace) || !runtime.renameTo(oldRuntime)) {
            finishPrepare("Could not install the prepared game.");
            return;
        }
        carryOver(previous, oldRuntime);
        deleteTree(previous);
        new File(ModuleBuilder.gameDir(this), "module.json").delete();   // the old module is for another workspace
        finishPrepare("The game is prepared.");
        if (buildAfterPrepare) startBuild();
    }

    // A new preparation keeps what the player made: saves, trophies, settings,
    // phone pairings and custom question packs (numbers 101 and up).
    private void carryOver(File from, File to) {
        if (!from.isDirectory()) return;
        String[] keep = {"pc-settings.ini", "input-settings.ini", "phone-pairing.txt", "gamedata", "dev_hdd0/home"};
        for (String path : keep) move(new File(from, path), new File(to, path));
        File[] titles = new File(from, "dev_hdd0/game").listFiles();
        if (titles != null) for (File title : titles) {
            File[] folders = new File(title, "USRDIR").listFiles();
            if (folders != null) for (File folder : folders) {
                Matcher pack = Pattern.compile("(?i)PACK(\\d{4})").matcher(folder.getName());
                if (pack.matches() && Integer.parseInt(pack.group(1)) >= 101)
                    move(folder, new File(to, "dev_hdd0/game/" + title.getName() + "/USRDIR/" + folder.getName()));
            }
        }
    }

    private static void move(File from, File to) {
        if (!from.exists()) return;
        deleteTree(to);
        to.getParentFile().mkdirs();
        if (!from.renameTo(to)) android.util.Log.w("BuzzSetup", "Could not keep " + from);
    }

    private void finishPrepare(String message) {
        preparing = false;
        android.util.Log.i("BuzzPrepare", message);
        endWork(message);
    }

    private static void deleteTree(File file) {
        File[] children = file.listFiles();
        if (children != null) for (File child : children) deleteTree(child);
        file.delete();
    }

    // --- Module build ---------------------------------------------------------

    private void startBuild() {
        if (running != null || preparing || packBusy) return;
        beginWork();
        ModuleBuilder builder = new ModuleBuilder(this, new ModuleBuilder.Listener() {
            @Override public void stage(String text) { runOnUiThread(() -> { stage.setText(text); append(text); }); }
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
                result = "Built " + familyName(module.optString("family")) + ". Ready to play.";
            } catch (Exception error) {
                result = "Build failed: " + error.getMessage();
            }
            final String message = result;
            android.util.Log.i("BuzzSetup", message);
            runOnUiThread(() -> {
                running = null;
                endWork(message);
                primary.requestFocus();
            });
        }, "BuzzModuleBuild").start();
    }

    private void startGame() {
        startActivity(new Intent(this, BuzzActivity.class));
        finish();
    }

    // --- Question packs ---------------------------------------------------------

    private void refreshPacks() {
        packList.removeAllViews();
        boolean ready = packs.titleId() != null;
        installPack.setEnabled(ready && !busy());
        if (!ready) {
            packHint.setText("Prepare the game first, then add question packs made with Question Studio (.edat files).");
            return;
        }
        java.util.List<PackStore.Pack> installed = packs.list();
        packHint.setText(installed.isEmpty()
            ? "No question packs yet. Install .edat packs made with Question Studio on PC. In the game they appear under Pack Game; Extras > Manage Quiz Packs turns them on or off."
            : "In the game: Pack Game plays them; Extras > Manage Quiz Packs turns them on or off.");
        for (PackStore.Pack pack : installed) {
            LinearLayout row = new LinearLayout(this);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setBackground(shape(0xff25253a, 12, 0));
            row.setPadding(dp(14), dp(10), dp(10), dp(10));
            LinearLayout words = new LinearLayout(this);
            words.setOrientation(LinearLayout.VERTICAL);
            TextView name = text(15, Color.WHITE, true);
            name.setText((pack.custom() ? "Pack " : "Game pack ") + pack.number + "  ·  " + PackStore.languageName(pack.language));
            words.addView(name);
            TextView info = text(12, TEXT_DIM, false);
            String origin = packs.origin(pack);
            String size = String.format(Locale.ROOT, "%.1f MB", pack.file.length() / 1048576.0);
            info.setText(pack.fileName + "  ·  " + size + (origin.isEmpty() || origin.equalsIgnoreCase(pack.fileName) ? "" : "  ·  from " + origin));
            info.setSingleLine(true);
            info.setEllipsize(TextUtils.TruncateAt.MIDDLE);
            words.addView(info);
            row.addView(words, new LinearLayout.LayoutParams(0, -2, 1));
            if (pack.custom()) {
                Button remove = button("Remove", false);
                remove.setTextSize(13);
                remove.setEnabled(!busy());
                remove.setOnClickListener(v -> new AlertDialog.Builder(this)
                    .setTitle("Remove pack " + pack.number + " (" + PackStore.languageName(pack.language) + ")?")
                    .setMessage("The pack is deleted from the game on this device. Copies elsewhere, such as in Downloads, are not touched.")
                    .setPositiveButton("Remove", (d, w) -> {
                        if (!packs.remove(pack)) append("Could not remove " + pack.fileName + ".");
                        refresh();
                    })
                    .setNegativeButton("Cancel", null).show());
                row.addView(remove, new LinearLayout.LayoutParams(-2, dp(40)));
            }
            LinearLayout.LayoutParams space = new LinearLayout.LayoutParams(-1, -2);
            space.bottomMargin = dp(8);
            packList.addView(row, space);
        }
    }

    private void pickPacks() {
        if (busy()) return;
        pick(PICK_PACK, true);
    }

    private String[] nameAndSize(Uri uri) {
        String name = uri.getLastPathSegment(), size = "-1";
        try (Cursor cursor = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                if (!cursor.isNull(0)) name = cursor.getString(0);
                if (!cursor.isNull(1)) size = Long.toString(cursor.getLong(1));
            }
        } catch (Exception ignored) { }
        return new String[] {name, size};
    }

    private void nextPack() {
        Uri uri = packQueue.poll();
        if (uri == null) { packBusy = false; progressBox.setVisibility(View.GONE); refresh(); return; }
        packBusy = true;
        refresh();
        String[] info = nameAndSize(uri);
        progressBox.setVisibility(View.VISIBLE);
        progress.setIndeterminate(false);
        progress.setMax(1000);
        progress.setProgress(0);
        stage.setText("Checking " + info[0]);
        elapsed.setText("");
        new Thread(() -> {
            try (InputStream input = getContentResolver().openInputStream(uri)) {
                if (input == null) throw new java.io.IOException("Cannot open the file.");
                long total = Long.parseLong(info[1]);
                PackStore.Staged staged = packs.stage(input, info[0], total, (done, all) -> {
                    if (all > 0) runOnUiThread(() -> progress.setProgress((int) (done * 1000 / all)));
                });
                runOnUiThread(() -> {
                    if (staged.replaces == null) placePack(staged);
                    else new AlertDialog.Builder(this).setTitle("Replace pack " + staged.number + "?")
                        .setMessage("Pack " + staged.number + " (" + PackStore.languageName(staged.language) + ") is already installed. Replace it with " + info[0] + "?")
                        .setPositiveButton("Replace", (d, w) -> placePack(staged))
                        .setNegativeButton("Keep the old one", (d, w) -> { packs.discard(staged); nextPack(); })
                        .setOnCancelListener(d -> { packs.discard(staged); nextPack(); })
                        .show();
                });
            } catch (Exception error) {
                runOnUiThread(() -> new AlertDialog.Builder(this).setTitle("Cannot install " + info[0])
                    .setMessage(String.valueOf(error.getMessage()))
                    .setPositiveButton("OK", null)
                    .setOnDismissListener(d -> nextPack()).show());
            }
        }, "PackInstall").start();
    }

    private void placePack(PackStore.Staged staged) {
        try {
            PackStore.Pack pack = packs.install(staged);
            append("Installed " + pack.fileName + ".");
            headline.setText("Pack " + pack.number + " installed");
        } catch (Exception error) {
            new AlertDialog.Builder(this).setTitle("Cannot install the pack").setMessage(String.valueOf(error.getMessage()))
                .setPositiveButton("OK", null).show();
        }
        nextPack();
    }
}
