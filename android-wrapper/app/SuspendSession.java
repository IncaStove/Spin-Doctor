// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

final class SuspendSession {
    private static final long FIRST_CHECKPOINT_MS = 3000;
    private static final long CHECKPOINT_INTERVAL_MS = 30000;
    private boolean enteredOptions;
    private long awaitingRestoreUntil;
    private long nextCheckpoint;
    private volatile boolean active;

    boolean active() { return active; }

    void reset() {
        enteredOptions = false;
        awaitingRestoreUntil = 0;
        active = false;
    }

    void restored(long now) {
        reset();
        awaitingRestoreUntil = now + 1000;
    }

    void observe(boolean title, boolean options, boolean gameResolution, long now) {
        if (awaitingRestoreUntil > 0) {
            if (!title && !options && gameResolution) {
                awaitingRestoreUntil = 0;
                enteredOptions = true;
            } else if (now < awaitingRestoreUntil) {
                return;
            } else {
                awaitingRestoreUntil = 0;
            }
        }
        if (title || options || !gameResolution) {
            active = false;
            enteredOptions = options;
            return;
        }
        if (enteredOptions && !active) markActive(now);
    }

    boolean checkpointDue(long now) {
        return active && now >= nextCheckpoint;
    }

    void checkpointAttempted(long now, boolean saved) {
        nextCheckpoint = now + (saved ? CHECKPOINT_INTERVAL_MS : FIRST_CHECKPOINT_MS);
    }

    private void markActive(long now) {
        nextCheckpoint = now + FIRST_CHECKPOINT_MS;
        active = true;
    }
}
