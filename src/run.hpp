// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "field.hpp"
#include <cstdint>
#include <iosfwd>

enum Mode { EMB, ENDLESS, HARD, MASTER };
enum Item { INVINCIBILITY, MULTIPLIER, SLOW, SHIELD, REWIND, INTEREST };
enum RunState { PLAYING, SHOP, FINISHED };

struct Run {
    static constexpr const wchar_t* modes[] = {L"EMB", L"Endless Random Grids", L"Hard Levels", L"Master Endless"};
    static constexpr const wchar_t* names[] = {L"Invincibility", L"Score Multiplier", L"Slow Motion", L"Shield", L"Rewind", L"Interest"};
    static constexpr const wchar_t* descriptions[] = {
        L"Protects you for 4 seconds when activated.", L"Doubles the next clear's points.",
        L"Halves spin speed for 6 seconds when activated.", L"Automatically blocks one hit.",
        L"Restores your position from up to 3 seconds ago.",
        L"Earn 200 extra points if you clear with 400 points in reserve."
    };
    static constexpr int cost[] = {450, 500, 300, 200, 350, 100};
    static constexpr int unlocks[] = {3, 6, 9, 12, 15, 18, 20, 21};
    int mode;
    int64_t seed;
    int stage = 0, state = PLAYING, item = -1;
    int64_t score = 0, wallet = 0;
    int twists = 0, difficulty = 1;
    bool standalone = false;
    bool authored = false;
    struct Checkpoint {
        int stage = 0, state = PLAYING, item = -1, lives = 3;
        int64_t score = 0, wallet = 0;
        std::array<int, 8> parts{};
    } checkpoint;
    int lives = 3, columns = 12, rows = 5, rerolls = 0, boughtParts = 0, boardActions = 0;
    bool boardHit = false;
    std::array<int, 8> parts{};
    std::vector<uint8_t> lifeClaims;
    static constexpr const wchar_t* partNames[] = {L"Salvage", L"Flywheel", L"Counterweight", L"Escapement",
        L"Capacitor", L"Reserve", L"Precision", L"Overdrive"};
    static constexpr const wchar_t* partRules[] = {
        L"+30 score per bonus peg, up to 450 per rank.", L"+8 score per distinct peg, up to 240 per rank.",
        L"+150 score per rank for transfers with both Swing and Flip.", L"Spin 10% slower per rank.",
        L"Invincibility and Slow Motion last 2 seconds longer per rank.", L"+20 score per 100 points held, up to 200 per rank.",
        L"+200 score per rank for a clear without a death or automatic rescue.",
        L"Spin 10% faster per rank and gain 25% more part score per rank."
    };
    static constexpr int partCosts[] = {600,650,550,700,500,650,600,800};

    int tier() const;
    int cycle() const;
    SpinGrid grid() const;
    std::wstring title() const;
    std::array<int, 3> offers() const;
    bool buy(int id);
    int64_t clear(int ticks, int pegs, int unusedItem, int bonus = 0, int distinct = 0);
    std::array<int, 2> partOffers() const;
    int partPrice(int id) const { return partCosts[id] * (parts[id] + 1); }
    int rerollPrice() const { return (rerolls + 1) * 100; }
    bool buyPart(int id);
    bool sellPart(int id);
    bool reroll();
    void markCheckpoint();
    void restoreCheckpoint();
    bool lifeClaimed() const;
    void claimLife();
    void next();
    Run retrySeed() const;
    int bosses() const;
    void write(std::ostream& out) const;
    static Run read(std::istream& in, int expectedMode);
};

struct BoardSession {
    struct FieldHistory { SpinGrid grid; Field field; };
    struct Snapshot {
        int position, ticks;
        SpinGrid::Visited visited;
        uint64_t time;
        std::optional<FieldHistory> field;
    };
    SpinGrid grid;
    int position, ticks = 0, item;
    SpinGrid::Visited visited;
    uint64_t nextTick = 0, lastContact = 0, shieldUntil = 0, slowUntil = 0;
    int queued = 0, spinPercent, boostMillis;
    int lifeCell = -1, usedActions = 0;
    int tempo = 1, bonusCell = -1;
    uint64_t bonusAt = 0, lostAt = 0;
    std::optional<Field> field;
    bool contact = false, lost = false, cleared = false, rescued = false;
    std::deque<Snapshot> history;

    explicit BoardSession(const Run& run);
    int interval(uint64_t now) const;
    void tick(uint64_t now, const std::array<bool, 6>& held);
    void press(int action, uint64_t now);
    void activate(uint64_t now);
    void resume(uint64_t now, uint64_t pausedAt);
private:
    Snapshot snapshot(uint64_t now) const;
    void placeLife(uint64_t seed);
    void move(int action, bool catchNow, uint64_t now);
};
