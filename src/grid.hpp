// Port of the supplied SpinGrid.java. Board topology and transition ordering are shared
// by the player and the solver. Keep random calls in order for seed compatibility.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

class JavaRandom {
    static constexpr uint64_t multiplier = 0x5deece66dULL;
    static constexpr uint64_t mask = (uint64_t{1} << 48) - 1;
    uint64_t state;
    uint32_t next(int bits) {
        state = (state * multiplier + 11) & mask;
        return static_cast<uint32_t>(state >> (48 - bits));
    }
public:
    explicit JavaRandom(uint64_t seed) : state((seed ^ multiplier) & mask) {}
    int nextInt(int bound) {
        if ((bound & -bound) == bound) return int((int64_t(bound) * next(31)) >> 31);
        for (;;) {
            const uint32_t bits = next(31);
            const uint32_t value = bits % unsigned(bound);
            if (bits - value + unsigned(bound - 1) < (uint32_t{1} << 31)) return int(value);
        }
    }
    bool nextBoolean() { return next(1) != 0; }
    uint64_t nextLong() {
        const uint64_t high = next(32);
        return (high << 32) + static_cast<int32_t>(next(32));
    }
};

inline int floorMod(int value, int divisor) {
    const int remainder = value % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}

// SPDX-License-Identifier: GPL-2.0-or-later


struct SpinGrid {
    static constexpr int WIDTH = 12, HEIGHT = 5, CELLS = WIDTH * HEIGHT;
    static constexpr int MAX_CELLS = 24 * 12;
    using Visited = std::bitset<MAX_CELLS>;
    int columns = WIDTH, rows = HEIGHT, cells = CELLS;
    int startCell = WIDTH * (HEIGHT / 2), exitCell = startCell + WIDTH - 1;
    static constexpr int START = WIDTH * (HEIGHT / 2);
    static constexpr int EXIT = START + WIDTH - 1;
    static constexpr int WAIT = 0, SWING = 1, FLIP = 2, BOUNCE = 3;
    static constexpr int PERIOD = 4;
    inline static constexpr int64_t CHALLENGES[] = {
        1253650584L, 665034523L, 915139331L, 1688487765L,
        614073289L, 1393078666L, 451566814L, 847875438L
    };
    inline static constexpr int DX[] = {1, 0, -1, 0};
    inline static constexpr int DY[] = {0, 1, 0, -1};
    static constexpr int LOST = -1;

    std::array<bool, MAX_CELLS> peg{};
    std::array<int, MAX_CELLS> hazard{};
    std::array<int, MAX_CELLS> key{};
    // Edges are mirrored at both ends. 1 = wall, 2..5 = timed gate offset.
    std::array<std::array<int, 4>, MAX_CELLS> edges{};
    std::array<int, MAX_CELLS> sentinel{};
    std::array<bool, MAX_CELLS> bonus{};
    inline static constexpr const char* SHAPES[] = {"Winding paths", "Open lattice", "Twin rails", "Clockwork ring", "Stepping rooms", "Crossroads"};
    inline static constexpr const char* BOSSES[] = {"Crossfire", "Gatekeeper", "Polarity", "Pulse", "Key chase", "Crosswind", "Tempo", "No bounce", "Commitment", "Mirror"};
    inline static constexpr const char* RULES[] = {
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
    std::array<bool, MAX_CELLS> inverter{};
    int theme, layout, modifiers;
    bool boss;
    int tier, speed, firstKey;
    int requiredKeys = 0;

    SpinGrid(int tier, int cycle, int layout, int theme, int selectedModifiers, int cols = WIDTH, int height = HEIGHT)
        : columns(cols), rows(height), cells(cols * height), startCell(cols * (height/2)),
          exitCell(startCell + cols - 1) {
        if (cols < 6 || cols > 24 || height < 5 || height > 12) throw std::invalid_argument("Invalid grid dimensions");
        this->tier = tier;
        this->layout = layout;
        this->theme = theme;
        boss = tier == 2;
        modifiers = boss ? (selectedModifiers < 0 ? chooseModifiers(theme, cycle) : selectedModifiers) : 0;
        sentinel.fill(-1);
        firstKey = hasTwist(4) ? 2 : tier == 3 ? 1 + cycle % 2 : 0;
        speed = (tier == 0 ? 330 : tier == 1 ? 285 : tier == 2 ? 260 : 235)
            - std::min(45, std::max(0, cycle) * 5);
        hazard.fill(-1);
    }

    static SpinGrid generate(int64_t seed, int tier, int cycle) {
        return generate(seed, tier, cycle, -1);
    }

    static SpinGrid challenge(int64_t seed,int tier,int stage,int modifiers) {
        JavaRandom rng(seed);
        const int side=rng.nextBoolean() ? 0 : HEIGHT-1;
        const int barriers=tier==3 ? 5 : 4;
        const int theme=floorMod(static_cast<int32_t>(seed),std::size(BOSSES));
        auto divide=[&](SpinGrid& board,bool timed) {
            for (int wall=0;wall<barriers;++wall) {
                const int opening=wall%2==0 ? side : HEIGHT-1-side;
                const int crossing=timed && wall%2==1 ? 2+(stage+wall)%4 : 0;
                for (int y=0;y<HEIGHT;++y)
                    board.edge(y*WIDTH+1+wall*2,0,y==opening ? crossing : 1);
            }
        };
        std::optional<SpinGrid> best;
        size_t length=0;
        for (int attempt=0;attempt<12;++attempt) {
            SpinGrid board(tier,0,1,theme,modifiers);
            board.populate(rng,0);
            divide(board,true);
            if (auto route=board.solution(true); route && route->size()>length) {
                length=route->size();
                best=std::move(board);
            }
        }
        if (best) return *best;
        SpinGrid board(tier,0,1,theme,modifiers);
        board.peg.fill(true);
        board.placeKeys(rng);
        divide(board,false);
        if (!board.solution(true)) throw std::runtime_error("No route through challenge board");
        for (int wall=0;wall<barriers;++wall) {
            const int opening=wall%2==0 ? side : HEIGHT-1-side;
            const int cell=opening*WIDTH+1+wall*2;
            board.edge(cell,0,2+(stage+wall)%4);
            if (!board.solution(true)) board.edge(cell,0,0);
        }
        for (int spike=0;spike<10;++spike) {
            const int cell=rng.nextInt(board.cells);
            if (cell==board.startCell || cell==board.exitCell || board.key[cell] || board.hazard[cell]>=0) continue;
            board.hazard[cell]=rng.nextInt(PERIOD);
            if (!board.solution(true)) board.hazard[cell]=-1;
        }
        for (int cell=0;cell<board.cells;++cell)
            board.bonus[cell]=cell!=board.startCell && cell!=board.exitCell && !board.key[cell]
                && board.hazard[cell]<0 && rng.nextInt(100)<23;
        return board;
    }

    static SpinGrid generate(int64_t seed, int tier, int cycle, int selectedModifiers) {
        if (selectedModifiers >= 0 && !validModifiers(selectedModifiers))
            throw std::invalid_argument("Incompatible modifiers");
        JavaRandom rng(seed);
        int layout = tier == 2 ? 1 : rng.nextInt(6);
        int twist = floorMod(static_cast<int32_t>(uint32_t(seed ^ (uint64_t(seed) >> 32)) + uint32_t(cycle)), std::size(BOSSES));
        std::optional<SpinGrid> best;
        int bestLength = -1;
        for (int attempt = 0; attempt < 70; attempt++) {
            SpinGrid board = SpinGrid(tier, cycle, layout, twist, selectedModifiers);
            board.populate(rng, cycle);
            auto route = board.solution(true);
            if (!route) continue;
            if (static_cast<int>(route->size()) > bestLength) {
                best = board;
                bestLength = static_cast<int>(route->size());
            }
            if (static_cast<int>(route->size()) >= (tier == 3 ? 45 : tier == 2 ? 34 : tier == 1 ? 24 : 18)) return board;
        }
        if (best) return *best;
        return fallback(seed, tier, cycle, selectedModifiers);
    }

    static SpinGrid fallback(int64_t seed, int tier, int cycle, int selectedModifiers) {
        JavaRandom rng(seed);
        int layout = tier == 2 ? 1 : rng.nextInt(6);
        int twist = floorMod(static_cast<int32_t>(uint32_t(seed ^ (uint64_t(seed) >> 32)) + uint32_t(cycle)), std::size(BOSSES));
        SpinGrid fallback = SpinGrid(tier, cycle, layout, twist, selectedModifiers);
        if (tier == 2 || layout == 1) fallback.peg.fill(true);
        else { JavaRandom shapeRng(seed); fallback.shape(shapeRng); }
        if (tier >= 1) fallback.placeKeys(rng);
        if (fallback.boss) fallback.applyBoss();
        if (fallback.solution(true).has_value()) return fallback;
        // Open any disconnected layout before relaxing timing hazards.
        fallback.peg.fill(true);
        if (fallback.solution(true).has_value()) return fallback;
        fallback.hazard.fill(-1);
        for (auto& edges : fallback.edges) edges.fill(0);
        if (fallback.solution(true) == std::nullopt) throw std::runtime_error("Could not create a completable board");
        return fallback;
    }

    void populate(JavaRandom& rng, int cycle) {
        shape(rng);
        // A few local obstacles create timing puzzles, leaving open space dominant.
        for (int n = 0; n < tier + 1; n++) {
            int at = rng.nextInt(cells), d = rng.nextInt(4), next = neighborAt(at, d);
            if (next >= 0 && peg[at] && peg[next] && at != startCell && next != exitCell) edge(at, d, 1);
        }
        if (tier >= 1) placeKeys(rng);
        int gates = tier == 0 ? 2 : 4 + tier * 2;
        for (int n = 0; n < gates; n++) {
            int at = 2 + rng.nextInt(cells - 4), d = rng.nextInt(4);
            if (peg[at] && neighborAt(at,d) >= 0 && peg[neighborAt(at,d)] && edges[at][d] == 0 && at != startCell && at != exitCell) edge(at, d, 2 + rng.nextInt(4));
        }
        int danger = tier == 0 ? 3 : tier == 1 ? 6 : tier == 2 ? 9 : 11;
        for (int n = 0; n < danger; n++) {
            int at = rng.nextInt(cells);
            if (!peg[at] || at == startCell || at == exitCell || key[at] != 0 || std::abs(at % columns) < 2) continue;
            hazard[at] = rng.nextInt(PERIOD);
        }
        // Clockwork sentries occupy their own pivot and sweep neighbouring pegs.
        int sentries = tier == 0 ? 0 : tier == 1 ? 1 : tier == 2 ? 2 + std::min(2, theme % 3) : 4;
        for (int n = 0; n < sentries; n++) {
            int at = (1 + rng.nextInt(rows - 2)) * columns + 2 + rng.nextInt(columns - 4);
            if (!peg[at] || key[at] != 0) continue;
            sentinel[at] = rng.nextInt(4);
            hazard[at] = -1;
        }
        if (boss) applyBoss();
        for (int at = 0; at < cells; at++)
            bonus[at] = peg[at] && at != startCell && at != exitCell && key[at] == 0
                && sentinel[at] < 0 && rng.nextInt(100) < 23 && hazard[at] < 0;
    }

    void shape(JavaRandom& rng) {
        if (layout == 1) {
            peg.fill(true);
        } else if (layout == 2) {
            int top = rng.nextBoolean() ? 0 : 1, bottom = rows - 1;
            for (int x = 0; x < columns; x++) {
                peg[top * columns + x] = peg[bottom * columns + x] = true;
                if (x == 0 || x == columns - 1 || x == columns / 2)
                    for (int y = top; y <= bottom; y++) peg[y * columns + x] = true;
            }
        } else if (layout == 3) {
            for (int x = 0; x < columns; x++) peg[x] = peg[(rows - 1) * columns + x] = true;
            for (int y = 0; y < rows; y++) peg[y * columns] = peg[y * columns + columns - 1] = true;
            int bridge = 3 + rng.nextInt(columns - 6);
            for (int y = 0; y < rows; y++) peg[y * columns + bridge] = true;
        } else if (layout == 4) {
            int row = rows / 2;
            for (int x = 0; x < columns; x++) {
                peg[row * columns + x] = true;
                if (x % 3 != 1) continue;
                int side = rng.nextBoolean() ? -1 : 1;
                for (int dx = 0; dx < 2; dx++)
                    for (int y = 0; y < 3; y++) peg[(row + side * y) * columns + x + dx] = true;
            }
        } else if (layout == 5) {
            for (int x = 0; x < columns; x++) peg[startCell + x] = true;
            for (int x = 1; x < columns - 1; x += 3)
                for (int y = 0; y < rows; y++) peg[y * columns + x] = true;
        } else {
            int row = rows / 2;
            peg[startCell] = true;
            for (int x = 1; x < columns; x++) {
                peg[row * columns + x] = true;
                int target = x == columns - 1 ? rows / 2 : rng.nextInt(rows);
                while (row != target) {
                    row += (target > row ? 1 : -1);
                    peg[row * columns + x] = true;
                }
            }
        }
        peg[startCell] = peg[exitCell] = true;
        // Seed-specific branches vary each family without filling its empty spaces.
        if (layout != 1) for (int n = 0; n < 5; n++) {
            int at = rng.nextInt(cells), next = neighborAt(at, rng.nextInt(4));
            if (peg[at] && next >= 0) peg[next] = true;
        }
    }

    void applyBoss() {
        if (hasTwist(1)) {
            for (int x : {3, 7})
                for (int y = 0; y < rows; y++) edge(y * columns + x, 0, 2 + (y % 2) * 2);
        }
        if (hasTwist(2)) {
            for (int x = 2; x < columns - 1; x += 3)
                for (int y = 0; y < rows; y++)
                    if (key[y * columns + x] == 0 && sentinel[y * columns + x] < 0)
                        inverter[y * columns + x] = true;
        }
        if (hasTwist(3)) {
            for (int i = 0; i < cells; i++)
                if (hazard[i] >= 0) hazard[i] = 2;
            for (int x = 3; x < columns - 2; x += 3)
                for (int y = 0; y < rows; y++) {
                    int i = y * columns + x;
                    if (key[i] == 0 && sentinel[i] < 0) hazard[i] = 2;
                }
        }
        if (hasTwist(4)) {
            key.fill(0);
            key[columns + columns - 3] = 2;
            key[(rows - 1) * columns + 2] = 1;
            // Objectives must remain collectable even if a sentry was selected there.
            for (int i = 0; i < cells; i++) if (key[i] != 0) {
                sentinel[i] = hazard[i] = -1;
            }
        }
    }

    float sentryAngle(int cell, float phase) const {
        int direction = hasTwist(0) && cell % 2 != 0 ? -1 : 1;
        return std::fmod(sentinel[cell] + direction * phase + 8, 4.0f);
    }

    bool hasTwist(int id) const { return (modifiers & (1 << id)) != 0; }

    static bool compatible(int a, int b) {
        // Crosswind would override Polarity; retaining Reverse avoids pairing
        // two action restrictions while a player is still learning them.
        return !((a == 5 && b == 2) || (a == 2 && b == 5)
            || (a == 7 && b == 8) || (a == 8 && b == 7));
    }

    static bool validModifiers(int mask) {
        if (mask < 0 || mask >= (1 << 10) || std::popcount(unsigned(mask)) > 3) return false;
        for (int a = 0; a < 10; a++) for (int b = a + 1; b < 10; b++)
            if ((mask & (1 << a)) != 0 && (mask & (1 << b)) != 0 && !compatible(a, b)) return false;
        return true;
    }

    static int chooseModifiers(int first, int cycle) {
        int count = cycle < 10 ? 1 : cycle < 20 ? 2 : 3;
        int mask = 1 << first;
        int candidates[10];
        for (int i = 0; i < 10; i++) candidates[i] = i;
        JavaRandom choices(0x517cc1b727220a95L ^ (int64_t(cycle) << 16) ^ first);
        for (int i = 10 - 1; i > 0; i--) {
            int j = choices.nextInt(i + 1);
            int old = candidates[i];
            candidates[i] = candidates[j];
            candidates[j] = old;
        }
        for (int next : candidates) {
            if (std::popcount(unsigned(mask)) == count) break;
            bool allowed = (mask & (1 << next)) == 0;
            for (int previous = 0; previous < 10; previous++)
                if ((mask & (1 << previous)) != 0 && !compatible(previous, next)) allowed = false;
            if (allowed) mask |= 1 << next;
        }
        return mask;
    }

    std::string description() const { return boss ? (modifiers == 0 ? "Open grid" : modifierText(false)) : SHAPES[layout]; }
    std::string rule() const {
        return boss && modifiers != 0 ? modifierText(true)
            : (requiredKeys == 0 ? "Reach the green exit. Silver pegs with blue shimmers give bonus points."
                : "Collect both keys, then reach the green exit. Silver pegs with blue shimmers give bonus points.");
    }

    std::string modifierText(bool rules) const {
        std::string text;
        for (int i = 0; i < 10; i++) if (hasTwist(i)) {
            if (text.length() > 0) text.append(rules ? "\n\n" : " + ");
            text.append(rules ? RULES[i] : BOSSES[i]);
        }
        return text;
    }

    int reverseInput(int state) const { return hasTwist(8) ? state : reverse(state); }

    int beatDuration(int state) const {
        if (!hasTwist(6)) return speed;
        return speed * (phase(state) % 2 == 0 ? 5 : 3) / 4;
    }

    void edge(int at, int direction, int value) {
        int next = neighborAt(at, direction);
        if (next < 0) return;
        edges[at][direction] = value;
        edges[next][(direction + 2) % 4] = value;
    }

    bool closed(int at, int direction, int phase) const {
        int edge = edges[at][direction];
        return edge == 1 || (edge >= 2 && (phase + edge - 2) % 4 < 2);
    }

    bool threatened(int at, int phase) const {
        if (at < 0) return false;
        if (sentinel[at] >= 0) return true;
        for (int d = 0; d < 4; d++) {
            int enemy = neighborAt(at, d);
            if (enemy >= 0 && sentinel[enemy] >= 0
                && (int)sentryAngle(enemy, phase) == (d + 2) % 4
                && !closed(enemy, (d + 2) % 4, phase)) return true;
        }
        return false;
    }

    int bonusCount(const Visited& visited) const {
        int result = 0;
        for (int i = 0; i < cells; i++) if (bonus[i] && visited[i]) result++;
        return result;
    }

    void placeKeys(JavaRandom& rng) {
        requiredKeys = 3;
        for (int side = 0; side < 2; side++) {
            int bit = 1 << side, count = 0, chosen = startCell;
            for (int i = 0; i < cells; i++) {
                int col = i % columns;
                if (peg[i] && (side == 0 ? col > 0 && col < columns / 2 : col >= columns / 2 && col < columns - 1)
                    && rng.nextInt(++count) == 0) chosen = i;
            }
            key[chosen] |= bit;
        }
    }

    static int neighborIn(int cell, int angle, int columns, int rows) {
        if (cell < 0) return -1;
        const int x = cell % columns + DX[angle], y = cell / columns + DY[angle];
        return x >= 0 && x < columns && y >= 0 && y < rows ? y * columns + x : -1;
    }
    static int neighbor(int cell, int angle) { return neighborIn(cell,angle,WIDTH,HEIGHT); }
    int neighborAt(int at, int angle) const { return neighborIn(at,angle,columns,rows); }
    int initialState() const { return encode(startCell,0,1,0,0); }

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

    bool clears(int s) const { return s >= 0 && cell(s) == exitCell && keys(s) == requiredKeys; }

    bool armed(int cell, int phase) const { return cell >= 0 && hazard[cell] == phase; }

    int advance(int state, int action, bool protectedHit) const {
        return step(state, action, protectedHit, false);
    }

    bool canCatchAtContact(int state) const {
        int at = cell(state), angle = SpinGrid::angle(state), next = neighborAt(at, angle);
        return next >= 0 && peg[next] && !closed(at, angle, phase(state));
    }

    int catchAtContact(int state, int action, bool protectedHit) const {
        return step(state, action, protectedHit, false, false);
    }

    int step(int state, int action, bool protectedHit, bool generous) const {
        return step(state, action, protectedHit, generous, true);
    }

    int step(int state, int action, bool protectedHit, bool generous, bool turn) const {
        if (hasTwist(7) && action == BOUNCE) action = WAIT;
        if (hasTwist(9)) {
            if (action == SWING) action = FLIP;
            else if (action == FLIP) action = SWING;
        }
        int at = cell(state), dir = direction(state), phase = (SpinGrid::phase(state) + (turn ? 1 : 0)) % PERIOD;
        int angle = (SpinGrid::angle(state) + (turn ? dir : 0) + 4) % 4, keys = SpinGrid::keys(state);
        int next = neighborAt(at, angle);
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

    std::optional<std::vector<int>> solution(bool generous, int via = -1) const {
        const int states = cells * 4 * 2 * PERIOD * 4;
        std::vector<int> previous(via < 0 ? states : states * 2);
        std::vector<uint8_t> actionUsed(previous.size());
        std::fill(previous.begin(), previous.end(), -1);
        std::deque<int> queue;
        int start = initialState();
        previous[start] = start;
        queue.push_back(start);
        while (!queue.empty()) {
            const int node = queue.front();
            queue.pop_front();
            const int state = node % states;
            if (clears(state) && (via < 0 || node >= states)) {
                int length = 0;
                for (int s = node; s != start; s = previous[s]) length++;
                std::vector<int> path(length);
                for (int i = length - 1, s = node; i >= 0; i--, s = previous[s]) path[i] = actionUsed[s];
                return path;
            }
            for (int a = 0; a < 8; a++) {
                int next = step(a >= 4 ? reverseInput(state) : state, a % 4, false, generous);
                if (next >= 0 && via >= 0 && (node >= states || cell(next) == via)) next += states;
                if (next >= 0 && previous[next] < 0) {
                    previous[next] = state;
                    actionUsed[next] = static_cast<uint8_t>(a);
                    queue.push_back(next);
                }
            }
        }
        return std::nullopt;
    }
};
