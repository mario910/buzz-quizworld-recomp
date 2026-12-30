package org.buzzrecomp.game;

// No Android or native dependencies. The UI samples a non-blocking counter.
final class StartupProgress {
    private long started = -1, nextReport;
    boolean finished;

    boolean update(long now, int work) {
        if (work < 0) finished = true;
        if (finished || work == 0) {
            started = -1;
            return false;
        }
        if (started < 0) {
            started = now;
            nextReport = now + 5000;
        }
        return now - started >= 450;
    }

    boolean reportDue(long now) {
        if (started < 0 || now < nextReport) return false;
        nextReport = now + 5000;
        return true;
    }
}
