package org.buzzrecomp.game;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayDeque;

// One background writer. Keep the last few counters even after a force-stop.
// Only fixed labels and numeric diagnostics go here, never the game log.
final class StartupTrace {
    private static final String NAME = "studio-startup.txt";
    private static final int LIMIT = 8192;
    private final File directory;
    private final String header;
    private final ArrayDeque<String> samples = new ArrayDeque<>();
    private boolean rotated;
    private int seconds;

    StartupTrace(File directory, long build, int api, boolean custom) {
        this.directory = directory;
        header = "[BuzzVK] build=" + build + " api=" + api + " customRequested=" + (custom ? 1 : 0);
    }

    // One tick per foreground second. Return true to stop the sampler.
    boolean tick(String snapshot, boolean menu) throws IOException {
        int now = seconds++;
        boolean done = snapshot.startsWith("ready ") || now >= 300;
        if (!done && now % 5 != 0) return false;
        if (samples.size() == 8) samples.removeFirst();
        samples.addLast("+" + now + "s overlay=" + (menu ? 1 : 0) + " " + snapshot);
        File file = new File(directory, NAME);
        File tmp = new File(directory, NAME + ".tmp");
        String text = header + "\n" + String.join("\n", samples) + "\n";
        Files.write(tmp.toPath(), text.getBytes(StandardCharsets.US_ASCII));
        if (!rotated && file.isFile()) replace(file, new File(directory, NAME + ".prev"));
        rotated = true;
        replace(tmp, file);
        return done;
    }

    private static void replace(File from, File to) throws IOException {
        Files.move(from.toPath(), to.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
    }

    static boolean available(File dir) {
        return new File(dir, NAME).isFile() || new File(dir, NAME + ".prev").isFile();
    }

    static String details(File dir) {
        StringBuilder text = new StringBuilder();
        for (String suffix : new String[]{".prev", ""}) {
            File file = new File(dir, NAME + suffix);
            if (!file.isFile() || file.length() > LIMIT) continue;
            try {
                String s = new String(Files.readAllBytes(file.toPath()), StandardCharsets.US_ASCII);
                if (s.startsWith("[BuzzVK] ")) text.append(file.getName()).append('\n').append(s);
            } catch (IOException ignored) { /* Launch may rotate while setup is open. */ }
        }
        return text.toString();
    }
}
