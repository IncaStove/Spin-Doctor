// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

final class RunProgress {
    static final int MASTERY_BOSS = 21;
    static final int[] HARD_UNLOCKS = {3, 6, 9, 12, 15, 18, 20, 21};

    static int completedBosses(ChallengeRun run) {
        if (run.mode != ChallengeRun.EMB) return 0;
        return (run.stage + (run.state == ChallengeRun.SHOP ? 1 : 0)) / 3;
    }

    static int unlockedHardLevels(int bosses) {
        int count = 0;
        for (int threshold : HARD_UNLOCKS) if (bosses >= threshold) count++;
        return count;
    }
}
