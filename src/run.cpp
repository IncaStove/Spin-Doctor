// SPDX-License-Identifier: GPL-2.0-or-later
#include "run.hpp"
#include "trap_boards.hpp"
#include <istream>
#include <ostream>

int Run::tier() const {
    return mode == MASTER ? 2 : mode == EMB ? stage % 3 : mode == HARD ? 3 : std::min(2, stage / 4);
}
int Run::cycle() const { return mode == EMB ? stage / 3 : stage; }
SpinGrid Run::grid() const {
    if (authored) return authoredGrid(stage);
    const int64_t boardSeed = mode == HARD ? SpinGrid::CHALLENGES[stage]
        : static_cast<int64_t>(JavaRandom(uint64_t(seed) ^ (0x9e3779b97f4a7c15ULL * (stage + 1))).nextLong());
    if (mode == MASTER || mode == HARD) return SpinGrid::challenge(boardSeed,tier(),stage,twists);
    return SpinGrid::generate(boardSeed, tier(), cycle());
}
std::wstring Run::title() const {
    if (authored) return trapBoards[stage].name;
    if (mode == MASTER) return L"Master Endless · Board " + std::to_wstring(stage + 1);
    if (mode == HARD) return L"Hard Level " + std::to_wstring(stage + 1);
    if (mode == ENDLESS) return L"Grid " + std::to_wstring(stage + 1);
    return L"Cycle " + std::to_wstring(cycle() + 1) + L" · " + (tier() == 0 ? L"Easy" : tier() == 1 ? L"Medium" : L"Boss");
}
std::array<int, 3> Run::offers() const {
    std::array<int, 6> all{0, 1, 2, 3, 4, 5};
    JavaRandom rng(uint64_t(seed) ^ (0x632be59bd9b4e019ULL * (stage + 1)));
    for (int i = 0; i < 3; ++i) std::swap(all[i], all[i + rng.nextInt(int(all.size()) - i)]);
    return {all[0], all[1], all[2]};
}
bool Run::buy(int id) {
    if (state != SHOP || item != -1 || id < 0 || id >= int(std::size(cost)) || wallet < cost[id]) return false;
    const auto list = offers();
    if (std::find(list.begin(), list.end(), id) == list.end()) return false;
    wallet -= cost[id];
    item = id;
    return true;
}
int64_t Run::clear(int ticks, int pegs, int unusedItem, int bonus, int distinct) {
    int64_t gained = 1000 + 1000 * std::clamp(pegs,0,4);
    if (unusedItem == MULTIPLIER) gained = std::min<int64_t>(5000,gained*2);
    if (unusedItem == INTEREST && wallet >= 400) gained += 200;
    gained = std::min<int64_t>(5000,gained);
    int64_t extra = std::min(450, bonus * 30) * parts[0] + std::min(240, distinct * 8) * parts[1]
        + ((boardActions & 6) == 6 ? 150 * parts[2] : 0)
        + std::min<int64_t>(200, (wallet / 100) * 20) * parts[5] + (!boardHit ? 200 * parts[6] : 0);
    extra = extra * (100 + 25 * parts[7]) / 100;
    if (unusedItem == MULTIPLIER) extra *= 2;
    extra = std::min<int64_t>(extra,5000-gained);
    score += gained + extra;
    if (mode == EMB) {
        wallet += gained;
        item = -1;
        state = SHOP;
    } else if (mode == HARD) {
        state = FINISHED;
    }
    return gained;
}
std::array<int, 2> Run::partOffers() const {
    std::array<int, 8> all{0,1,2,3,4,5,6,7};
    JavaRandom random(uint64_t(seed) ^ (uint64_t(stage) * 1327217884ULL) ^ (uint64_t(rerolls) * 7146057691288625177ULL));
    for (int i = 0; i < 8; ++i) std::swap(all[i], all[i + random.nextInt(8-i)]);
    return {all[0], all[1]};
}
bool Run::buyPart(int id) {
    if (!standalone || mode != EMB || state != SHOP || id < 0 || id >= 8 || parts[id] >= 2
        || (boughtParts & (1<<id)) || wallet < partPrice(id)) return false;
    if (!parts[id] && std::count_if(parts.begin(), parts.end(), [](int rank) { return rank > 0; }) >= 3) return false;
    const auto listed = partOffers();
    if (std::find(listed.begin(), listed.end(), id) == listed.end()) return false;
    wallet -= partPrice(id);
    ++parts[id];
    boughtParts |= 1<<id;
    return true;
}
bool Run::sellPart(int id) {
    if (!standalone || mode != EMB || state != SHOP || id < 0 || id >= 8 || !parts[id]) return false;
    wallet += partCosts[id] * parts[id] * (parts[id]+1) / 4;
    parts[id] = 0;
    return true;
}
bool Run::reroll() {
    if (!standalone || mode != EMB || state != SHOP || rerolls >= 20 || wallet < rerollPrice()) return false;
    wallet -= rerollPrice();
    ++rerolls;
    return true;
}
void Run::markCheckpoint() { checkpoint = {stage,state,item,lives,score,wallet,parts}; }
void Run::restoreCheckpoint() {
    stage = checkpoint.stage;
    state = checkpoint.state;
    item = checkpoint.item;
    score = checkpoint.score;
    wallet = checkpoint.wallet;
    lives = std::max(3,checkpoint.lives);
    parts = checkpoint.parts;
    rerolls = boughtParts = boardActions = 0;
    boardHit = false;
}
bool Run::lifeClaimed() const {
    return size_t(stage/8) < lifeClaims.size() && (lifeClaims[stage/8] & (1<<(stage%8)));
}
void Run::claimLife() {
    if (lives >= 5 || lifeClaimed()) return;
    if (lifeClaims.size() <= size_t(stage/8)) lifeClaims.resize(stage/8+1);
    lifeClaims[stage/8] |= uint8_t(1<<(stage%8));
    ++lives;
}
void Run::next() {
    ++stage;
    state = PLAYING;
    rerolls = boughtParts = boardActions = 0;
    boardHit = false;
    if (stage%3 == 0) markCheckpoint();
}
Run Run::retrySeed() const {
    Run retry{mode, seed};
    retry.twists = twists;
    retry.difficulty = difficulty;
    retry.standalone = standalone;
    retry.columns = columns;
    retry.rows = rows;
    return retry;
}
int Run::bosses() const { return mode == EMB ? (stage + (state == SHOP)) / 3 : 0; }

namespace {
template <typename T> void writeBig(std::ostream& out, T value) {
    for (int shift = int(sizeof(T) - 1) * 8; shift >= 0; shift -= 8) out.put(char(uint64_t(value) >> shift));
}
template <typename T> T readBig(std::istream& in) {
    uint64_t value = 0;
    for (size_t i = 0; i < sizeof(T); ++i) {
        const int byte = in.get();
        if (byte == EOF) throw std::runtime_error("Truncated run file");
        value = (value << 8) | uint64_t(byte);
    }
    return static_cast<T>(value);
}
}
void Run::write(std::ostream& out) const {
    writeBig<int32_t>(out, standalone ? 5 : 2);
    writeBig<int32_t>(out, mode);
    writeBig(out, seed);
    writeBig<int32_t>(out, stage);
    writeBig<int32_t>(out, state);
    writeBig<int32_t>(out, item);
    writeBig(out, score);
    writeBig(out, wallet);
    writeBig<int32_t>(out, twists);
    writeBig<int32_t>(out, difficulty);
    if (standalone) {
        writeBig<int32_t>(out, lives);
        writeBig<int32_t>(out, checkpoint.stage);
        writeBig<int32_t>(out, checkpoint.state);
        writeBig(out, checkpoint.score);
        writeBig(out, checkpoint.wallet);
        writeBig<int32_t>(out, checkpoint.item);
        writeBig<int32_t>(out, checkpoint.lives);
        writeBig<int32_t>(out, int32_t(lifeClaims.size()));
        out.write(reinterpret_cast<const char*>(lifeClaims.data()), lifeClaims.size());
        writeBig<int32_t>(out, columns);
        writeBig<int32_t>(out, rows);
        for (const int rank : parts) writeBig<int32_t>(out, rank);
        for (const int rank : checkpoint.parts) writeBig<int32_t>(out, rank);
        writeBig<int32_t>(out, rerolls);
        writeBig<int32_t>(out, boughtParts);
        writeBig<int32_t>(out, boardActions);
        writeBig<uint8_t>(out, boardHit);
    }
    if (!out) throw std::runtime_error("Could not write run file");
}
Run Run::read(std::istream& in, int expectedMode) {
    const int format = readBig<int32_t>(in);
    const int mode = readBig<int32_t>(in);
    if (format < 1 || format > 5 || mode < EMB || mode > MASTER || (expectedMode >= 0 && mode != expectedMode))
        throw std::runtime_error("Unsupported run file or wrong game mode");
    Run result{mode, readBig<int64_t>(in)};
    result.stage = readBig<int32_t>(in);
    result.state = readBig<int32_t>(in);
    result.item = readBig<int32_t>(in);
    result.score = readBig<int64_t>(in);
    result.wallet = readBig<int64_t>(in);
    if (format >= 2) {
        result.twists = readBig<int32_t>(in);
        result.difficulty = readBig<int32_t>(in);
    }
    result.standalone = format >= 3;
    if (format >= 3) {
        result.lives = readBig<int32_t>(in);
        auto& saved = result.checkpoint;
        saved.stage = readBig<int32_t>(in);
        saved.state = readBig<int32_t>(in);
        saved.score = readBig<int64_t>(in);
        saved.wallet = readBig<int64_t>(in);
        saved.item = readBig<int32_t>(in);
        saved.lives = readBig<int32_t>(in);
        const int count = readBig<int32_t>(in);
        if (count < 0 || count > 125001 || result.lives < 0 || result.lives > 5 || saved.lives < 0
            || saved.lives > 5 || saved.stage < 0 || saved.stage > result.stage || saved.score < 0 || saved.wallet < 0
            || saved.state < PLAYING || saved.state > SHOP || (saved.state == SHOP && mode != EMB)
            || saved.item < -1 || saved.item > INTEREST)
            throw std::runtime_error("Invalid run checkpoint");
        result.lifeClaims.resize(count);
        in.read(reinterpret_cast<char*>(result.lifeClaims.data()),count);
        if (!in || (count == 125001 && result.lifeClaims.back() > 1)) throw std::runtime_error("Invalid life claims");
    } else result.markCheckpoint();
    if (format >= 4) {
        result.columns = readBig<int32_t>(in);
        result.rows = readBig<int32_t>(in);
        if (result.columns < 6 || result.columns > 24 || result.rows < 5 || result.rows > 12)
            throw std::runtime_error("Invalid saved board geometry");
    }
    if (format >= 5) {
        for (int& rank : result.parts) rank = readBig<int32_t>(in);
        for (int& rank : result.checkpoint.parts) rank = readBig<int32_t>(in);
        result.rerolls = readBig<int32_t>(in);
        result.boughtParts = readBig<int32_t>(in);
        result.boardActions = readBig<int32_t>(in);
        result.boardHit = readBig<uint8_t>(in) != 0;
        auto validRanks = [mode](const auto& list) {
            if (std::any_of(list.begin(),list.end(),[](int rank) { return rank<0 || rank>2; })) return false;
            return std::count_if(list.begin(),list.end(),[](int rank) { return rank>0; }) <= (mode==EMB ? 3 : 0);
        };
        if (!validRanks(result.parts) || !validRanks(result.checkpoint.parts) || result.rerolls < 0 || result.rerolls > 20
            || result.boughtParts < 0 || result.boughtParts > 255 || result.boardActions < 0 || result.boardActions > 15)
            throw std::runtime_error("Invalid run parts");
    }
    if (result.stage < 0 || result.stage > 1'000'000 || (mode == HARD && result.stage >= int(std::size(SpinGrid::CHALLENGES)))
        || result.state < PLAYING || result.state > FINISHED || (result.state == SHOP && mode != EMB)
        || (result.state == FINISHED && mode != HARD) || result.item < -1 || result.item > INTEREST
        || result.score < 0 || result.wallet < 0 || !SpinGrid::validModifiers(result.twists)
        || result.difficulty < 0 || result.difficulty > 2 || in.peek() != EOF)
        throw std::runtime_error("Invalid run file");
    return result;
}

BoardSession::BoardSession(const Run& run) : grid(run.grid()), position(grid.initialState()), item(run.item),
    spinPercent(100 + 10*run.parts[3] - 10*run.parts[7]), boostMillis(2000*run.parts[4]) {
    if (run.authored) {
        const auto& design=trapBoards[run.stage];
        if (design.placedFuse.front() != 0) {
            field.emplace();
            field->kinds=design.fieldTraps;
            field->columns=grid.columns;
            field->rows=grid.rows;
            field->fuse.assign(design.placedFuse.begin(),design.placedFuse.end());
            field->lighter=field->fuse.front();
            field->bomb=field->fuse.back();
            field->validatedRoute=grid.solution(true).value();
        } else if (design.fieldTraps) {
            field=Field::generate(grid,SpinGrid::CHALLENGES[run.stage],3,-1,design.fieldTraps);
            if (!field) throw std::runtime_error("Could not place the traps while keeping the exit reachable");
        }
        return;
    }
    if (!run.standalone) return;
    const int64_t seed = static_cast<int64_t>(JavaRandom(uint64_t(run.seed) ^ (0x9e3779b97f4a7c15ULL * (run.stage+1))).nextLong());
    if (run.mode != HARD && !run.lifeClaimed()) placeLife(seed);
    if (run.mode != EMB || run.tier() != 2)
        field=Field::generate(grid,run.mode==HARD ? SpinGrid::CHALLENGES[run.stage] : seed,run.tier(),lifeCell);
}
void BoardSession::placeLife(uint64_t seed) {
    JavaRandom random(uint64_t(seed) ^ 5244412191898207935ULL);
    if (random.nextInt(5) != 0) return;
    const auto path = grid.solution(true);
    if (!path) return;
    int state = grid.initialState();
    SpinGrid::Visited route;
    route.set(grid.startCell);
    for (const int action : *path) {
        if (action >= 4) state = grid.reverseInput(state);
        state = grid.advance(state, action%4, false);
        route.set(SpinGrid::cell(state));
    }
    std::vector<int> candidates;
    for (int i=0;i<grid.cells;++i) {
        if (grid.peg[i] && !grid.key[i] && grid.hazard[i]<0 && grid.sentinel[i]<0 && !grid.inverter[i]
            && !route[i] && i%grid.columns>=2 && i/grid.columns!=grid.rows/2)
            candidates.push_back(i);
    }
    for (int i=int(candidates.size())-1;i>0;--i) std::swap(candidates[i],candidates[random.nextInt(i+1)]);
    for (int i=0;i<std::min(8,int(candidates.size()));++i) if (grid.solution(true,candidates[i])) {
        lifeCell=candidates[i];
        grid.bonus[lifeCell]=false;
        break;
    }
}
int BoardSession::interval(uint64_t now) const {
    int duration = grid.beatDuration(position);
    constexpr int tempoScale[] = {180,100,78};
    duration = duration * tempoScale[tempo] / 100;
    duration = duration * spinPercent / 100;
    return duration * (now < slowUntil ? 2 : 1);
}
void BoardSession::move(int action, bool catchNow, uint64_t now) {
    const auto transition = [&](bool protection) {
        return catchNow ? grid.catchAtContact(position, action, protection) : grid.advance(position, action, protection);
    };
    int next = field ? field->transition(grid,position,action,now < shieldUntil,!catchNow)
        : transition(now < shieldUntil);
    if (next < 0 && item == SHIELD) {
        rescued = true;
        item = -1;
        next = field ? field->forcedResult : transition(true);
    }
    if (next < 0 && item == REWIND && !history.empty()) {
        rescued = true;
        activate(now);
        next = position;
    }
    if (next < 0) {
        lost = true;
        lostAt = now;
        return;
    }
    if (SpinGrid::cell(position) != SpinGrid::cell(next)) usedActions |= 1<<action;
    position = next;
    const int at=SpinGrid::cell(position);
    if (grid.bonus[at] && !visited[at]) { bonusAt=now; bonusCell=at; }
    visited.set(SpinGrid::cell(position));
    if (!catchNow) ++ticks;
    cleared = grid.clears(position);
}
void BoardSession::tick(uint64_t now, const std::array<bool, 6>& held) {
    if (now < nextTick || lost || cleared) return;
    history.push_back(snapshot(now));
    while (history.size() > 1 && now - history.front().time > 3000) history.pop_front();
    int action = queued;
    queued = 0;
    if (!action) {
        for (const int candidate : {SpinGrid::FLIP, SpinGrid::SWING, SpinGrid::BOUNCE}) {
            if (held[candidate]) { action = candidate; break; }
        }
    }
    move(action, false, now);
    contact = action == SpinGrid::WAIT && !lost && !cleared;
    lastContact = now;
    nextTick = now + interval(now);
}
void BoardSession::press(int action, uint64_t now) {
    if (lost || cleared) return;
    if (action == 4) {
        if (grid.hasTwist(8)) return;
        const int duration=interval(now);
        const auto remaining=nextTick>now ? std::min<uint64_t>(duration,nextTick-now) : 0;
        const auto elapsed=duration-remaining;
        if (elapsed>0) {
            const int oldAngle=SpinGrid::angle(position);
            const int dir=SpinGrid::direction(position);
            position=SpinGrid::encode(SpinGrid::cell(position),(oldAngle+dir+4)%4,-dir,
                                      SpinGrid::phase(position),SpinGrid::keys(position));
            nextTick=now+elapsed;
            contact=false;
        } else position=grid.reverseInput(position);
    } else if (action == 5) {
        activate(now);
    } else if (contact && now - lastContact <= uint64_t(std::min(70, interval(now) / 4))
        && grid.canCatchAtContact(position)
        && (!field || !field->closedDoor(SpinGrid::cell(position),SpinGrid::angle(position)))
        && !(action == SpinGrid::BOUNCE && grid.hasTwist(7))) {
        contact = false;
        queued = 0;
        history.push_back(snapshot(now));
        move(action, true, now);
    } else {
        queued = action;
    }
}
void BoardSession::activate(uint64_t now) {
    if (item == INVINCIBILITY) shieldUntil = now + 4000 + boostMillis;
    else if (item == SLOW) slowUntil = now + 6000 + boostMillis;
    else if (item == REWIND && !history.empty()) {
        const Snapshot snapshot = history.front();
        position = snapshot.position;
        ticks = snapshot.ticks;
        visited = snapshot.visited;
        if (snapshot.field) {
            grid=snapshot.field->grid;
            field=snapshot.field->field;
        }
        history.clear();
    } else return;
    item = -1;
}
BoardSession::Snapshot BoardSession::snapshot(uint64_t now) const {
    Snapshot saved{position,ticks,visited,now,{}};
    if (field) saved.field=FieldHistory{grid,*field};
    return saved;
}
void BoardSession::resume(uint64_t now, uint64_t pausedAt) {
    const auto elapsed = now - pausedAt;
    if (shieldUntil) shieldUntil += elapsed;
    if (slowUntil) slowUntil += elapsed;
    for (auto& snapshot : history) snapshot.time += elapsed;
    queued = 0;
    contact = false;
    nextTick = now + interval(now);
}
