package org.buzzrecomp.game;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.Bundle;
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

/**
 * Launcher of split builds: shows whether the game module matches this app and
 * builds it from the prepared workspace, then starts the game.
 *
 * Debug builds accept --ez buzz_setup_build true to start a build unattended.
 */
public class SetupActivity extends Activity {
    private static ModuleBuilder running;    // one build per process
    private TextView status, detail;
    private ProgressBar progress;
    private Button build, play;
    private final StringBuilder log = new StringBuilder();

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        boolean debuggable = (getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        boolean autoBuild = debuggable && getIntent().getBooleanExtra("buzz_setup_build", false);
        if (!autoBuild && running == null && ModuleBuilder.currentModule(this) != null
                && !getIntent().getBooleanExtra("buzz_setup", false)) {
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
        build = new Button(this);
        build.setText("Build game");
        build.setOnClickListener(v -> startBuild());
        play = new Button(this);
        play.setText("Play");
        play.setOnClickListener(v -> startGame());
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
        if (autoBuild) startBuild();
    }

    private void refresh() {
        JSONObject module = ModuleBuilder.currentModule(this);
        File generation = new File(ModuleBuilder.workspaceDir(this), "analysis/game-generation.json");
        if (running != null) {
            build.setEnabled(false);
            play.setEnabled(false);
            return;
        }
        play.setEnabled(module != null);
        build.setEnabled(generation.isFile());
        if (module != null) status.setText("Ready: " + module.optString("family") + ".");
        else if (generation.isFile()) status.setText("The game is prepared. Build it for this app version (about 6 minutes).");
        else status.setText("No prepared game found. Prepare your copy of the game first.");
    }

    private void append(String line) {
        log.append(line).append('\n');
        detail.setText(log);
    }

    private void startBuild() {
        if (running != null) return;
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
