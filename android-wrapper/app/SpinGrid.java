// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

import java.util.ArrayDeque;
import java.util.Arrays;
import java.util.Random;

final class SpinGrid {
    static final int WIDTH = 12, HEIGHT = 5, CELLS = WIDTH * HEIGHT;
    static final int START = WIDTH * (HEIGHT / 2);
    static final int EXIT = START + WIDTH - 1;
    static final int WAIT = 0, SWING = 1, FLIP = 2, BOUNCE = 3;
    static final int PERIOD = 4;
    static final long[] CHALLENGES = {
        1253650584L, 665034523L, 915139331L, 1688487765L,
        614073289L, 1393078666L, 451566814L, 847875438L
    };
    private static final int[] DX = {1, 0, -1, 0};
    private static final int[] DY = {0, 1, 0, -1};
    private static final int STATES = CELLS * 4 * 2 * PERIOD * 4;
    private static final int LOST = -1;

    final boolean[] peg = new boolean[CELLS];
    final int[] hazard = new int[CELLS];
    final int[] key = new int[CELLS];
    // Edges are mirrored at both ends. 1 = wall, 2..5 = timed gate offset.
    final int[][] edges = new int[CELLS][4];
    final int[] sentinel = new int[CELLS];
    final boolean[] bonus = new boolean[CELLS];
    static final String[] SHAPES = {"Winding paths", "Open lattice", "Twin rails", "Clockwork ring", "Stepping rooms", "Crossroads"};
    static final String[] BOSSES = {"Crossfire", "Gatekeeper", "Polarity", "Pulse", "Key chase", "Crosswind", "Tempo", "No bounce", "Commitment", "Mirror"};
    static final String[] RULES = {
        "Red sentries alternate their spin direction. Watch both approaches.",
        "Amber gates divide the full grid into timed crossings.",
        "Violet pegs reverse your spin when you land on them.",
        "Spiked pegs pulse together. Cross during their quiet beat.",
        "Collect violet first, then gold, across a guarded full grid.",
        "Every transfer sets your hand spinning clockwise.",
        "A repeating long-short beat changes the speed. Hazards follow the same beat.",
        "Bounce is disabled. Swing, Flip and Reverse remain available.",
        "Reverse is disabled. Plan ahead with Swing, Flip and Bounce.",
        "Swing and Flip exchange their effects."
    };
    final boolean[] inverter = new boolean[CELLS];
    final int theme, layout, modifiers;
    final boolean boss;
    final int tier, speed, firstKey;
    int requiredKeys;

    private SpinGrid(int tier, int cycle, int layout, int theme, int selectedModifiers) {
        this.tier = tier;
        this.layout = layout;
        this.theme = theme;
        boss = tier == 2;
        modifiers = boss ? (selectedModifiers < 0 ? chooseModifiers(theme, cycle) : selectedModifiers) : 0;
        Arrays.fill(sentinel, -1);
        firstKey = hasTwist(4) ? 2 : tier == 3 ? 1 + cycle % 2 : 0;
        speed = (tier == 0 ? 330 : tier == 1 ? 285 : tier == 2 ? 260 : 235)
            - Math.min(45, Math.max(0, cycle) * 5);
        Arrays.fill(hazard, -1);
    }

    static SpinGrid generate(long seed, int tier, int cycle) {
        return generate(seed, tier, cycle, -1);
    }

    static SpinGrid challenge(long seed, int tier, int stage, int modifiers) {
        Random rng = new Random(seed);
        int side = rng.nextBoolean() ? 0 : HEIGHT - 1;
        int barriers = tier == 3 ? 5 : 4;
        int theme = Math.floorMod((int)seed, BOSSES.length);
        SpinGrid best = null;
        int length = 0;
        for (int attempt = 0; attempt < 12; ++attempt) {
            SpinGrid board = new SpinGrid(tier, 0, 1, theme, modifiers);
            board.populate(rng, 0);
            board.divide(side, barriers, stage, true);
            int[] route = board.solution(true);
            if (route != null && route.length > length) {
                length = route.length;
                best = board;
            }
        }
        if (best != null) return best;
        SpinGrid board = new SpinGrid(tier, 0, 1, theme, modifiers);
        Arrays.fill(board.peg, true);
        board.placeKeys(rng);
        board.divide(side, barriers, stage, false);
        if (board.solution(true) == null) throw new IllegalStateException("No route through challenge board");
        for (int wall = 0; wall < barriers; ++wall) {
            int opening = wall % 2 == 0 ? side : HEIGHT - 1 - side;
            int cell = opening * WIDTH + 1 + wall * 2;
            board.edge(cell, 0, 2 + (stage + wall) % 4);
            if (board.solution(true) == null) board.edge(cell, 0, 0);
        }
        for (int spike = 0; spike < 10; ++spike) {
            int cell = rng.nextInt(CELLS);
            if (cell == START || cell == EXIT || board.key[cell] != 0 || board.hazard[cell] >= 0) continue;
            board.hazard[cell] = rng.nextInt(PERIOD);
            if (board.solution(true) == null) board.hazard[cell] = -1;
        }
        for (int cell = 0; cell < CELLS; ++cell)
            board.bonus[cell] = cell != START && cell != EXIT && board.key[cell] == 0
                && board.hazard[cell] < 0 && rng.nextInt(100) < 23;
        return board;
    }

    private void divide(int side, int barriers, int stage, boolean timed) {
        for (int wall = 0; wall < barriers; ++wall) {
            int opening = wall % 2 == 0 ? side : HEIGHT - 1 - side;
            int crossing = timed && wall % 2 == 1 ? 2 + (stage + wall) % 4 : 0;
            for (int y = 0; y < HEIGHT; ++y) edge(y * WIDTH + 1 + wall * 2, 0, y == opening ? crossing : 1);
        }
    }

    static SpinGrid generate(long seed, int tier, int cycle, int selectedModifiers) {
        if (selectedModifiers >= 0 && !validModifiers(selectedModifiers))
            throw new IllegalArgumentException("Incompatible modifiers");
        Random rng = new Random(seed);
        int layout = tier == 2 ? 1 : rng.nextInt(SHAPES.length);
        int twist = Math.floorMod((int)(seed ^ (seed >>> 32)) + cycle, BOSSES.length);
        SpinGrid best = null;
        int bestLength = -1;
        for (int attempt = 0; attempt < 70; attempt++) {
            SpinGrid board = new SpinGrid(tier, cycle, layout, twist, selectedModifiers);
            board.populate(rng, cycle);
            int[] route = board.solution(true);
            if (route == null) continue;
            if (route.length > bestLength) {
                best = board;
                bestLength = route.length;
            }
            if (route.length >= (tier == 3 ? 45 : tier == 2 ? 34 : tier == 1 ? 24 : 18)) return board;
        }
        if (best != null) return best;
        return fallback(seed, tier, cycle, selectedModifiers);
    }

    static SpinGrid fallback(long seed, int tier, int cycle, int selectedModifiers) {
        Random rng = new Random(seed);
        int layout = tier == 2 ? 1 : rng.nextInt(SHAPES.length);
        int twist = Math.floorMod((int)(seed ^ (seed >>> 32)) + cycle, BOSSES.length);
        SpinGrid fallback = new SpinGrid(tier, cycle, layout, twist, selectedModifiers);
        if (tier == 2 || layout == 1) Arrays.fill(fallback.peg, true);
        else fallback.shape(new Random(seed));
        if (tier >= 1) fallback.placeKeys(rng);
        if (fallback.boss) fallback.applyBoss(rng);
        if (fallback.solution(true) != null) return fallback;
        // Open any disconnected layout before relaxing timing hazards.
        Arrays.fill(fallback.peg, true);
        if (fallback.solution(true) != null) return fallback;
        Arrays.fill(fallback.hazard, -1);
        for (int[] edges : fallback.edges) Arrays.fill(edges, 0);
        if (fallback.solution(true) == null) throw new IllegalStateException("Could not create a completable board");
        return fallback;
    }

    private void populate(Random rng, int cycle) {
        shape(rng);
        // A few local obstacles create timing puzzles, leaving open space dominant.
        for (int n = 0; n < tier + 1; n++) {
            int at = rng.nextInt(CELLS), d = rng.nextInt(4), next = neighbor(at, d);
            if (next >= 0 && peg[at] && peg[next] && at != START && next != EXIT) edge(at, d, 1);
        }
        if (tier >= 1) placeKeys(rng);
        int gates = tier == 0 ? 2 : 4 + tier * 2;
        for (int n = 0; n < gates; n++) {
            int at = 2 + rng.nextInt(CELLS - 4), d = rng.nextInt(4);
            if (peg[at] && neighbor(at,d) >= 0 && peg[neighbor(at,d)] && edges[at][d] == 0 && at != START && at != EXIT) edge(at, d, 2 + rng.nextInt(4));
        }
        int danger = tier == 0 ? 3 : tier == 1 ? 6 : tier == 2 ? 9 : 11;
        for (int n = 0; n < danger; n++) {
            int at = rng.nextInt(CELLS);
            if (!peg[at] || at == START || at == EXIT || key[at] != 0 || Math.abs(at % WIDTH) < 2) continue;
            hazard[at] = rng.nextInt(PERIOD);
        }
        // Clockwork sentries occupy their own pivot and sweep neighbouring pegs.
        int sentries = tier == 0 ? 0 : tier == 1 ? 1 : tier == 2 ? 2 + Math.min(2, theme % 3) : 4;
        for (int n = 0; n < sentries; n++) {
            int at = (1 + rng.nextInt(HEIGHT - 2)) * WIDTH + 2 + rng.nextInt(WIDTH - 4);
            if (!peg[at] || key[at] != 0) continue;
            sentinel[at] = rng.nextInt(4);
            hazard[at] = -1;
        }
        if (boss) applyBoss(rng);
        for (int at = 0; at < CELLS; at++)
            bonus[at] = peg[at] && at != START && at != EXIT && key[at] == 0
                && sentinel[at] < 0 && rng.nextInt(100) < 23 && hazard[at] < 0;
    }

    private void shape(Random rng) {
        if (layout == 1) {
            Arrays.fill(peg, true);
        } else if (layout == 2) {
            int top = rng.nextBoolean() ? 0 : 1, bottom = HEIGHT - 1;
            for (int x = 0; x < WIDTH; x++) {
                peg[top * WIDTH + x] = peg[bottom * WIDTH + x] = true;
                if (x == 0 || x == WIDTH - 1 || x == WIDTH / 2)
                    for (int y = top; y <= bottom; y++) peg[y * WIDTH + x] = true;
            }
        } else if (layout == 3) {
            for (int x = 0; x < WIDTH; x++) peg[x] = peg[(HEIGHT - 1) * WIDTH + x] = true;
            for (int y = 0; y < HEIGHT; y++) peg[y * WIDTH] = peg[y * WIDTH + WIDTH - 1] = true;
            int bridge = 3 + rng.nextInt(WIDTH - 6);
            for (int y = 0; y < HEIGHT; y++) peg[y * WIDTH + bridge] = true;
        } else if (layout == 4) {
            int row = HEIGHT / 2;
            for (int x = 0; x < WIDTH; x++) {
                peg[row * WIDTH + x] = true;
                if (x % 3 != 1) continue;
                int side = rng.nextBoolean() ? -1 : 1;
                for (int dx = 0; dx < 2; dx++)
                    for (int y = 0; y < 3; y++) peg[(row + side * y) * WIDTH + x + dx] = true;
            }
        } else if (layout == 5) {
            for (int x = 0; x < WIDTH; x++) peg[START + x] = true;
            for (int x = 1; x < WIDTH - 1; x += 3)
                for (int y = 0; y < HEIGHT; y++) peg[y * WIDTH + x] = true;
        } else {
            int row = HEIGHT / 2;
            peg[START] = true;
            for (int x = 1; x < WIDTH; x++) {
                peg[row * WIDTH + x] = true;
                int target = x == WIDTH - 1 ? HEIGHT / 2 : rng.nextInt(HEIGHT);
                while (row != target) {
                    row += Integer.signum(target - row);
                    peg[row * WIDTH + x] = true;
                }
            }
        }
        peg[START] = peg[EXIT] = true;
        // Seed-specific branches vary each family without filling its empty spaces.
        if (layout != 1) for (int n = 0; n < 5; n++) {
            int at = rng.nextInt(CELLS), next = neighbor(at, rng.nextInt(4));
            if (peg[at] && next >= 0) peg[next] = true;
        }
    }

    private void applyBoss(Random rng) {
        if (hasTwist(1)) {
            for (int x : new int[] {3, 7})
                for (int y = 0; y < HEIGHT; y++) edge(y * WIDTH + x, 0, 2 + (y % 2) * 2);
        }
        if (hasTwist(2)) {
            for (int x = 2; x < WIDTH - 1; x += 3)
                for (int y = 0; y < HEIGHT; y++)
                    if (key[y * WIDTH + x] == 0 && sentinel[y * WIDTH + x] < 0)
                        inverter[y * WIDTH + x] = true;
        }
        if (hasTwist(3)) {
            for (int i = 0; i < CELLS; i++)
                if (hazard[i] >= 0) hazard[i] = 2;
            for (int x = 3; x < WIDTH - 2; x += 3)
                for (int y = 0; y < HEIGHT; y++) {
                    int i = y * WIDTH + x;
                    if (key[i] == 0 && sentinel[i] < 0) hazard[i] = 2;
                }
        }
        if (hasTwist(4)) {
            Arrays.fill(key, 0);
            key[WIDTH + WIDTH - 3] = 2;
            key[(HEIGHT - 1) * WIDTH + 2] = 1;
            // Objectives must remain collectable even if a sentry was selected there.
            for (int i = 0; i < CELLS; i++) if (key[i] != 0) {
                sentinel[i] = hazard[i] = -1;
            }
        }
    }

    float sentryAngle(int cell, float phase) {
        int direction = hasTwist(0) && cell % 2 != 0 ? -1 : 1;
        return (sentinel[cell] + direction * phase + 8) % 4;
    }

    boolean hasTwist(int id) { return (modifiers & (1 << id)) != 0; }

    static boolean compatible(int a, int b) {
        // Crosswind would override Polarity; retaining Reverse avoids pairing
        // two action restrictions while a player is still learning them.
        return !((a == 5 && b == 2) || (a == 2 && b == 5)
            || (a == 7 && b == 8) || (a == 8 && b == 7));
    }

    static boolean validModifiers(int mask) {
        if (mask < 0 || mask >= (1 << BOSSES.length) || Integer.bitCount(mask) > 3) return false;
        for (int a = 0; a < BOSSES.length; a++) for (int b = a + 1; b < BOSSES.length; b++)
            if ((mask & (1 << a)) != 0 && (mask & (1 << b)) != 0 && !compatible(a, b)) return false;
        return true;
    }

    private static int chooseModifiers(int first, int cycle) {
        int count = cycle < 10 ? 1 : cycle < 20 ? 2 : 3;
        int mask = 1 << first;
        int[] candidates = new int[BOSSES.length];
        for (int i = 0; i < candidates.length; i++) candidates[i] = i;
        Random choices = new Random(0x517cc1b727220a95L ^ ((long)cycle << 16) ^ first);
        for (int i = candidates.length - 1; i > 0; i--) {
            int j = choices.nextInt(i + 1);
            int old = candidates[i];
            candidates[i] = candidates[j];
            candidates[j] = old;
        }
        for (int next : candidates) {
            if (Integer.bitCount(mask) == count) break;
            boolean allowed = (mask & (1 << next)) == 0;
            for (int previous = 0; previous < BOSSES.length; previous++)
                if ((mask & (1 << previous)) != 0 && !compatible(previous, next)) allowed = false;
            if (allowed) mask |= 1 << next;
        }
        return mask;
    }

    String description() { return boss ? (modifiers == 0 ? "Open grid" : modifierText(false)) : SHAPES[layout]; }
    String rule() {
        return boss && modifiers != 0 ? modifierText(true)
            : (requiredKeys == 0 ? "Reach the green exit. Silver pegs with blue shimmers give bonus points."
                : "Collect both keys, then reach the green exit. Silver pegs with blue shimmers give bonus points.");
    }

    private String modifierText(boolean rules) {
        StringBuilder text = new StringBuilder();
        for (int i = 0; i < BOSSES.length; i++) if (hasTwist(i)) {
            if (text.length() > 0) text.append(rules ? "\n\n" : " + ");
            text.append(rules ? RULES[i] : BOSSES[i]);
        }
        return text.toString();
    }

    int reverseInput(int state) { return hasTwist(8) ? state : reverse(state); }

    int beatDuration(int state) {
        if (!hasTwist(6)) return speed;
        return speed * (phase(state) % 2 == 0 ? 5 : 3) / 4;
    }

    private void edge(int at, int direction, int value) {
        int next = neighbor(at, direction);
        if (next < 0) return;
        edges[at][direction] = value;
        edges[next][(direction + 2) % 4] = value;
    }

    boolean closed(int at, int direction, int phase) {
        int edge = edges[at][direction];
        return edge == 1 || (edge >= 2 && (phase + edge - 2) % 4 < 2);
    }

    boolean threatened(int at, int phase) {
        if (at < 0) return false;
        if (sentinel[at] >= 0) return true;
        for (int d = 0; d < 4; d++) {
            int enemy = neighbor(at, d);
            if (enemy >= 0 && sentinel[enemy] >= 0
                && (int)sentryAngle(enemy, phase) == (d + 2) % 4
                && !closed(enemy, (d + 2) % 4, phase)) return true;
        }
        return false;
    }

    int bonusCount(long visited) {
        int result = 0;
        for (int i = 0; i < CELLS; i++) if (bonus[i] && (visited & (1L << i)) != 0) result++;
        return result;
    }

    private void placeKeys(Random rng) {
        requiredKeys = 3;
        for (int side = 0; side < 2; side++) {
            int bit = 1 << side, count = 0, chosen = START;
            for (int i = 0; i < CELLS; i++) {
                int col = i % WIDTH;
                if (peg[i] && (side == 0 ? col > 0 && col < WIDTH / 2 : col >= WIDTH / 2 && col < WIDTH - 1)
                    && rng.nextInt(++count) == 0) chosen = i;
            }
            key[chosen] |= bit;
        }
    }

    static int neighbor(int cell, int angle) {
        int x = cell % WIDTH + DX[angle], y = cell / WIDTH + DY[angle];
        return x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT ? y * WIDTH + x : -1;
    }

    static int initial() { return encode(START, 0, 1, 0, 0); }
    static int cell(int state) { return state / (4 * 2 * PERIOD * 4); }
    static int angle(int state) { return (state / (2 * PERIOD * 4)) % 4; }
    static int direction(int state) { return (state / (PERIOD * 4)) % 2 == 0 ? -1 : 1; }
    static int phase(int state) { return (state / 4) % PERIOD; }
    static int keys(int state) { return state % 4; }

    static int encode(int cell, int angle, int dir, int phase, int keys) {
        return (((cell * 4 + angle) * 2 + (dir > 0 ? 1 : 0)) * PERIOD + phase) * 4 + keys;
    }

    static int reverse(int s) {
        return encode(cell(s), angle(s), -direction(s), phase(s), keys(s));
    }

    boolean clears(int s) { return s >= 0 && cell(s) == EXIT && keys(s) == requiredKeys; }

    boolean armed(int cell, int phase) { return cell >= 0 && hazard[cell] == phase; }

    int advance(int state, int action, boolean protectedHit) {
        return step(state, action, protectedHit, false);
    }

    boolean canCatchAtContact(int state) {
        int at = cell(state), angle = angle(state), next = neighbor(at, angle);
        return next >= 0 && peg[next] && !closed(at, angle, phase(state));
    }

    int catchAtContact(int state, int action, boolean protectedHit) {
        return step(state, action, protectedHit, false, false);
    }

    private int step(int state, int action, boolean protectedHit, boolean generous) {
        return step(state, action, protectedHit, generous, true);
    }

    private int step(int state, int action, boolean protectedHit, boolean generous, boolean turn) {
        if (hasTwist(7) && action == BOUNCE) action = WAIT;
        if (hasTwist(9)) {
            if (action == SWING) action = FLIP;
            else if (action == FLIP) action = SWING;
        }
        int at = cell(state), dir = direction(state), phase = (phase(state) + (turn ? 1 : 0)) % PERIOD;
        int angle = (angle(state) + (turn ? dir : 0) + 4) % 4, keys = keys(state);
        int next = neighbor(at, angle);
        if (!protectedHit && (armed(at,phase) || (next>=0 && !closed(at,angle,phase) && armed(next,phase))))
            return LOST;
        if (next >= 0 && closed(at, angle, phase)) {
            dir = -dir;
        } else if (next >= 0 && peg[next]) {
            if (action == SWING || action == FLIP) {
                // In validation an optional stricter pass reserves an extra tick by
                // requiring safe arrival and a safe opportunity to stop on the peg.
                if (!protectedHit && (armed(next, phase) || threatened(next, phase)
                    || (generous && armed(next, (phase + 1) % PERIOD)))) return LOST;
                at = next;
                if (inverter[at]) dir = -dir;
                angle = (angle + 2) % 4;
                if (action == SWING) dir = -dir;
                if (hasTwist(5)) dir = 1;
            } else if (action == BOUNCE) {
                dir = -dir;
            }
        }
        if (!protectedHit && threatened(at, phase)) return LOST;
        int collected = key[at];
        if (firstKey != 0 && keys == 0) collected &= firstKey;
        return encode(at, angle, dir, phase, keys | collected);
    }

    int[] solution(boolean generous) {
        int[] previous = new int[STATES];
        byte[] actionUsed = new byte[STATES];
        Arrays.fill(previous, -1);
        ArrayDeque<Integer> queue = new ArrayDeque<>();
        int start = initial();
        previous[start] = start;
        queue.add(start);
        while (!queue.isEmpty()) {
            int state = queue.remove();
            if (clears(state)) {
                int length = 0;
                for (int s = state; s != start; s = previous[s]) length++;
                int[] path = new int[length];
                for (int i = length - 1, s = state; i >= 0; i--, s = previous[s]) path[i] = actionUsed[s];
                return path;
            }
            for (int a = 0; a < 8; a++) {
                int next = step(a >= 4 ? reverseInput(state) : state, a % 4, false, generous);
                if (next >= 0 && previous[next] < 0) {
                    previous[next] = state;
                    actionUsed[next] = (byte)a;
                    queue.add(next);
                }
            }
        }
        return null;
    }
}
