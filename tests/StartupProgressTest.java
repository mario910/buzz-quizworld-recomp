package org.buzzrecomp.game;

public class StartupProgressTest {
    public static void main(String[] args) {
        StartupProgress p = new StartupProgress();
        assert !p.update(0, 0);
        assert !p.update(150, 1);
        assert !p.update(300, 0);
        assert !p.update(5000, 2);
        assert !p.update(5449, 15);
        assert p.update(5450, 21);
        assert !p.reportDue(9999);
        assert p.reportDue(10000);
        assert !p.reportDue(10001);
        assert !p.update(0, 0); // Pause or menu.
        assert !p.update(17000, 25);
        assert p.update(18000, 25); // Still animates during a blocked call.
        assert !p.update(18001, -1) && p.finished;
        assert !p.update(21000, 5);
        System.out.println("PASS: delayed loading indicator, stalled frame, pause, completion and logging");
    }
}
