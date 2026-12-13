package org.buzzrecomp.game;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Process;
import android.os.SystemClock;
import java.io.File;

/**
 * Restarts the game from the settings menu. Runs in its own process
 * (":restart"): it waits until the game process has exited, so the new game
 * loads its libraries and GPU driver fresh, then opens the game and exits.
 * Starting from a visible activity also satisfies Android's background
 * activity-start limits, which an alarm from a dead process would not.
 * It has its own task affinity: in the game's task it would be removed with
 * the game (finishAndRemoveTask), and Android would bring another task forward.
 */
public class RestartActivity extends Activity {
    static final String EXTRA_PID = "buzz_restart_pid";

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        final int pid = getIntent().getIntExtra(EXTRA_PID, 0);
        new Thread(() -> {
            long deadline = SystemClock.elapsedRealtime() + 5000;
            while (pid > 0 && new File("/proc/" + pid).exists() && SystemClock.elapsedRealtime() < deadline)
                SystemClock.sleep(50);
            runOnUiThread(() -> {
                try {
                    startActivity(new Intent(this, BuzzActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
                    overridePendingTransition(0, 0);
                    finish();
                    overridePendingTransition(0, 0);
                } finally {
                    Process.killProcess(Process.myPid());
                }
            });
        }, "BuzzRestart").start();
    }
}
