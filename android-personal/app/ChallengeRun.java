// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.util.Arrays;
import java.util.Random;

final class ChallengeRun {
    static final int EMB = 0, ENDLESS = 1, HARD = 2, MASTER = 3;
    static final int INVINCIBILITY = 0, MULTIPLIER = 1, SLOW = 2, SHIELD = 3, REWIND = 4, INTEREST = 5;
    static final String[] NAMES = {"Invincibility", "Score Multiplier", "Slow Motion", "Shield", "Rewind", "Interest"};
    static final String[] DESCRIPTIONS = {
        "Protects you for 4 seconds when activated.",
        "Doubles the next clear’s points.",
        "Halves spin speed for 6 seconds when activated.",
        "Automatically blocks one hit.",
        "Restores your position from up to 3 seconds ago.",
        "Earn 200 extra points if you clear with 400 points in reserve."
    };
    static final int[] COST = {450, 500, 300, 200, 350, 100};
    static final int PLAYING = 0, SHOP = 1, FINISHED = 2;
    private static final int FORMAT = 2;
    final int mode;
    final long seed;
    int stage, state = PLAYING, item = -1;
    long score, wallet;
    int masterTwists, masterDifficulty = 1;
    private int[] offers;

    ChallengeRun(int mode, long seed, int stage) {
        this.mode = mode;
        this.seed = seed;
        this.stage = stage;
    }

    int tier() { return mode == MASTER ? 2 : mode == EMB ? stage % 3 : mode == HARD ? 3 : Math.min(2, stage / 4); }
    int cycle() { return mode == EMB ? stage / 3 : stage; }

    SpinGrid grid() {
        long boardSeed = mode == HARD ? SpinGrid.CHALLENGES[stage]
            : new Random(seed ^ (0x9e3779b97f4a7c15L * (stage + 1L))).nextLong();
        if (mode == MASTER || mode == HARD) return SpinGrid.challenge(boardSeed, tier(), stage, masterTwists);
        return SpinGrid.generate(boardSeed, tier(), cycle());
    }

    String title() {
        if (mode == MASTER) return "Master Endless · Board " + (stage + 1);
        if (mode == HARD) return "Hard Level " + (stage + 1);
        if (mode == ENDLESS) return "Grid " + (stage + 1);
        return "Cycle " + (cycle() + 1) + " · " + (tier() == 0 ? "Easy" : tier() == 1 ? "Medium" : "Boss");
    }

    int[] offers() {
        if (offers == null) {
            int[] all = {0, 1, 2, 3, 4, 5};
            Random rng = new Random(seed ^ (0x632be59bd9b4e019L * (stage + 1L)));
            for (int i = 0; i < 3; i++) {
                int j = i + rng.nextInt(all.length - i);
                int tmp = all[i];
                all[i] = all[j];
                all[j] = tmp;
            }
            offers = Arrays.copyOf(all, 3);
        }
        return offers.clone();
    }

    boolean buy(int id) {
        if (state != SHOP || item != -1 || id < 0 || id >= COST.length || wallet < COST[id]) return false;
        boolean listed = false;
        for (int offer : offers()) if (offer == id) listed = true;
        if (!listed) return false;
        wallet -= COST[id];
        item = id;
        return true;
    }

    long clear(int ticks, int pegs, int unusedItem) {
        long gained = 1000 + 1000L * Math.min(4,Math.max(0,pegs));
        if (unusedItem == MULTIPLIER) gained = Math.min(5000,gained*2);
        if (unusedItem == INTEREST && wallet >= 400) gained += 200;
        gained = Math.min(5000,gained);
        score += gained;
        if (mode == EMB) {
            wallet += gained;
            item = -1;
            state = SHOP;
        } else if (mode == HARD) {
            state = FINISHED;
        }
        return gained;
    }

    void next() {
        stage++;
        state = PLAYING;
        offers = null;
    }

    ChallengeRun retrySeed() {
        ChallengeRun retry = new ChallengeRun(mode, seed, 0);
        retry.masterTwists = masterTwists;
        retry.masterDifficulty = masterDifficulty;
        return retry;
    }

    void write(DataOutputStream data) throws IOException {
        data.writeInt(FORMAT);
        data.writeInt(mode);
        data.writeLong(seed);
        data.writeInt(stage);
        data.writeInt(state);
        data.writeInt(item);
        data.writeLong(score);
        data.writeLong(wallet);
        data.writeInt(masterTwists);
        data.writeInt(masterDifficulty);
    }

    static ChallengeRun read(DataInputStream data, int expectedMode) throws IOException {
        int format = data.readInt();
        if ((format != 1 && format != FORMAT) || data.readInt() != expectedMode) throw new IOException("Unknown run format");
        long seed = data.readLong();
        int stage = data.readInt();
        if (stage < 0 || stage > 1_000_000 || (expectedMode == HARD && stage >= SpinGrid.CHALLENGES.length))
            throw new IOException("Invalid stage");
        ChallengeRun run = new ChallengeRun(expectedMode, seed, stage);
        run.state = data.readInt();
        run.item = data.readInt();
        run.score = data.readLong();
        run.wallet = data.readLong();
        if (format >= 2) {
            run.masterTwists = data.readInt();
            run.masterDifficulty = data.readInt();
        }
        if (expectedMode < 0 || expectedMode > MASTER || !SpinGrid.validModifiers(run.masterTwists)
            || run.masterDifficulty < 0 || run.masterDifficulty > 2) throw new IOException("Invalid configuration");
        if ((expectedMode != EMB && run.state == SHOP)
            || (expectedMode != HARD && run.state == FINISHED)) throw new IOException("Invalid mode state");
        if (run.state < PLAYING || run.state > FINISHED || run.item < -1 || run.item >= NAMES.length
                || run.score < 0 || run.wallet < 0) throw new IOException("Invalid run");
        return run;
    }
}
