package org.buzzrecomp.game;

import java.io.File;
import java.nio.file.Files;

public class StartupTraceTest {
    public static void main(String[] args) throws Exception {
        File dir = Files.createTempDirectory("buzz-startup").toFile();
        try {
            assert !StartupTrace.available(dir);
            StartupTrace a = new StartupTrace(dir, 123, 35, false);
            assert !a.tick("sample completed=20 draws=4 pipeline=0/1", false);
            assert StartupTrace.available(dir);
            assert StartupTrace.details(dir).contains("pipeline=0/1");
            assert !a.tick("sample skipped", false);
            assert !StartupTrace.details(dir).contains("skipped");
            assert a.tick("ready studio=3", false);
            assert StartupTrace.details(dir).contains("ready studio=3");
            StartupTrace b = new StartupTrace(dir, 124, 35, true);
            for (int i=0; i<=300; ++i)
                assert b.tick("sample draws=4 fence=12/1", true) == (i==300);
            String log = StartupTrace.details(dir);
            assert log.contains("build=123") && log.contains("build=124");
            assert log.contains("+300s overlay=1") && !log.contains("+260s");
            assert log.contains("fence=12/1");
            StartupTrace c = new StartupTrace(dir, 125, 35, false);
            assert c.tick("ready studio=3", false);
            assert !StartupTrace.details(dir).contains("build=123");
            assert StartupTrace.details(dir).contains("build=124");
            Files.write(new File(dir, "studio-startup.txt").toPath(), new byte[9000]);
            assert !StartupTrace.details(dir).contains("build=125");
            System.out.println("PASS: live samples, fast completion, stalled startup, bounded files and restart");
        } finally {
            for (File file : dir.listFiles()) Files.delete(file.toPath());
            Files.delete(dir.toPath());
        }
    }
}
