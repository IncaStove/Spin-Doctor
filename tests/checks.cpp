// SPDX-License-Identifier: GPL-2.0-or-later
#include "run.hpp"
#include "trap_boards.hpp"
#include <iostream>
#include <sstream>

void check(bool condition,const char* description) {
    if (!condition) throw std::runtime_error(description);
}
void solve(const SpinGrid& grid) {
    const auto path=grid.solution(true);
    check(path.has_value(),"Missing safe path");
    int state=grid.initialState();
    for (const int action : *path) {
        if (action>=4) state=grid.reverseInput(state);
        state=grid.advance(state,action%4,false);
        check(state>=0,"Solver path hit a hazard");
    }
    check(grid.clears(state),"Solver path failed to clear");
}
int main() {
    for (int mask=0;mask<1024;++mask) if (SpinGrid::validModifiers(mask)) {
        auto master=SpinGrid::challenge(42,2,0,mask);
        check(master.modifiers==mask && master.edges[SpinGrid::START+1][0]==1,"Master crossing or modifiers lost");
        solve(master);
        auto grid=SpinGrid::fallback(42,2,0,mask);
        solve(grid);
        grid.peg.fill(true);
        grid.hazard.fill(-1);
        grid.sentinel.fill(-1);
        grid.inverter.fill(false);
        for (auto& edge : grid.edges) edge.fill(0);
        const int start=SpinGrid::initial(), east=SpinGrid::neighbor(SpinGrid::START,0);
        check(grid.canCatchAtContact(start),"Aligned peg must be catchable");
        for (const int action : {SpinGrid::SWING,SpinGrid::FLIP}) {
            const int caught=grid.catchAtContact(start,action,false);
            check(caught>=0 && SpinGrid::cell(caught)==east,"Contact must catch the aligned peg");
            check(SpinGrid::phase(caught)==SpinGrid::phase(start),"Catch advanced hazards");
            check(SpinGrid::angle(caught)==2,"Catch changed hand contact point");
        }
        grid.hazard[east]=SpinGrid::phase(start);
        check(grid.catchAtContact(start,SpinGrid::SWING,false)<0,"Catch ignored spike");
        check(grid.catchAtContact(start,SpinGrid::SWING,true)>=0,"Catch ignored shield");
        grid.edges[SpinGrid::START][0]=1;
        check(!grid.canCatchAtContact(start),"Catch ignored wall");
    }
    for (int i=0;i<8;++i) {
        auto hard=Run{HARD,101,i}.grid();
        check(hard.edges[SpinGrid::START+1][0]==1 && hard.edges[SpinGrid::START+3][0]==1,
            "Hard board bypasses the wall crossings");
        solve(hard);
    }
    Run customFeedback{HARD,0,8};
    customFeedback.authored=true;
    BoardSession feedback(customFeedback);
    feedback.resume(100,100);
    const auto reverseAt=100+feedback.interval(100)/4;
    feedback.press(4,reverseAt);
    check(SpinGrid::angle(feedback.position)==1 && SpinGrid::direction(feedback.position)==-1
        && feedback.nextTick==2*reverseAt-100,"Reverse did not track back to the previous contact");
    Run scoring{HARD,0,0};
    check(scoring.clear(30,0,-1)==1000 && scoring.clear(30,1,-1)==2000
        && scoring.clear(30,8,MULTIPLIER)==5000,"Board scoring did not apply the bonus cap");
    feedback.tempo=0;
    const int slow=feedback.interval(100);
    feedback.tempo=2;
    check(slow>=2*feedback.interval(100),"Custom slow and fast speeds are too close");
    const int east=feedback.grid.startCell+1;
    feedback.grid.bonus[east]=true;
    feedback.position=SpinGrid::encode(feedback.grid.startCell,3,1,0,0);
    feedback.resume(100,100);
    feedback.press(SpinGrid::SWING,100);
    const auto pickupAt=feedback.nextTick;
    feedback.tick(pickupAt,{});
    check(feedback.bonusCell==east && feedback.bonusAt==pickupAt && feedback.visited[east],"Bonus feedback was not recorded");
    feedback.grid.sentinel[east]=0;
    feedback.tick(feedback.nextTick,{});
    check(feedback.lost && feedback.lostAt>=100,"Death feedback was not recorded");
    for (int tier=0;tier<4;++tier) for (int i=0;i<20;++i) solve(SpinGrid::generate(i*7919,tier,i));
    Run run{EMB,-81920,62,SHOP,-1,2000,1600};
    check(run.bosses()==21,"Mastery unlock boundary");
    const auto item=run.offers()[0];
    check(run.buy(item) && !run.buy(item),"Shop purchase constraints");
    std::stringstream file;
    run.write(file);
    check(file.str().size()==52,"Android version 2 layout");
    auto restored=Run::read(file,EMB);
    check(restored.offers()==run.offers() && restored.seed==run.seed && restored.item==item
        && restored.wallet==run.wallet && restored.bosses()==21,"Run resume changed state");
    auto raw=file.str();
    raw.resize(44);
    raw[3]=1;
    std::istringstream legacy(raw);
    check(Run::read(legacy,EMB).difficulty==1,"Version 1 defaults");
    std::istringstream trailing(raw+"x");
    bool rejected=false;
    try { Run::read(trailing,EMB); } catch (const std::runtime_error&) { rejected=true; }
    check(rejected,"Trailing bytes accepted");
    Run standalone{EMB,2048,3,SHOP,-1,3000,3000};
    standalone.standalone=true;
    standalone.lives=4;
    const int part=standalone.partOffers()[0];
    check(standalone.buyPart(part) && !standalone.buyPart(part),"Part slot and per-shop purchase");
    standalone.claimLife();
    standalone.claimLife();
    check(standalone.lives==5 && standalone.lifeClaimed(),"Extra life collection");
    standalone.markCheckpoint();
    std::stringstream apkSave;
    standalone.write(apkSave);
    auto copy=Run::read(apkSave,EMB);
    check(copy.standalone && copy.parts==standalone.parts && copy.lifeClaimed(),"APK format 5 round trip");
    copy.lives=0;
    copy.wallet=0;
    copy.restoreCheckpoint();
    check(copy.lives==5 && copy.wallet==standalone.wallet,"Checkpoint restore");
    int trapCoverage=0;
    for (int stage=0;stage<int(std::size(trapBoards));++stage) {
        Run custom{HARD,0,stage};
        custom.authored=true;
        try {
            BoardSession session(custom);
            check(session.grid.columns==20 && session.grid.rows==9,"Custom field dimensions changed");
            const auto& g=session.grid;
            check(std::count(g.peg.begin(),g.peg.end(),true)>=80,"Custom board too sparse");
            check(g.requiredKeys==(stage<2 || stage>=8 ? 0 : stage<5 ? 1 : 3),"Wrong key progression");
            int junctions=0;
            SpinGrid::Visited reachable;
            reachable.set(g.startCell);
            for(int pass=0;pass<g.cells;pass++) {
                bool changed=false;
                for(int i=0;i<g.cells;i++) if(reachable[i]) {
                    for(int d=0;d<4;d++){
                        int n=g.neighborAt(i,d);
                        if(n>=0 && g.peg[n] && !reachable[n] && g.edges[i][d]!=1){
                            reachable.set(n);
                            changed=true;
                        }
                    }
                }
                if(!changed)break;
            }
            for(int i=0;i<g.cells;i++) if(g.peg[i]){
                check(reachable[i],"Isolated custom peg");
                int degree=0;
                for(int d=0;d<4;d++){
                    int n=g.neighborAt(i,d);
                    degree+=n>=0 && g.peg[n] && g.edges[i][d]!=1;
                }
                if(degree>=3)junctions++;
                if(i%20<4)check(g.hazard[i]<0 && g.sentinel[i]<0,"Unsafe custom opening");
            }
            check(junctions>=10,"Custom board has too few choices");
            solve(session.grid);
            if (stage==8) {
                for(int phase=0;phase<SpinGrid::PERIOD;++phase)
                    check(g.closed(88,0,phase)!=g.closed(90,0,phase),"Counterbeat gates must alternate");
            }
            if (session.field) {
                auto field=*session.field;
                auto replayGrid=session.grid;
                trapCoverage|=field.kinds;
                int state=session.grid.initialState();
                for (const int action : field.validatedRoute) {
                    if (action>=4) state=replayGrid.reverseInput(state);
                    state=field.transition(replayGrid,state,action%4,false,true);
                    check(state>=0,"Authored trap board route failed");
                }
                check(replayGrid.clears(state),"Authored trap board exit unreachable");
                if (stage==9) {
                    check(!field.spent && replayGrid.edges[91][0]==1,"Breakwater detour requires the blast");
                    auto fuse=session.field.value();
                    const int lighter=fuse.lighter;
                    const int approach=SpinGrid::encode(lighter-1,0,1,0,0);
                    fuse.before(replayGrid,approach,false);
                    check(fuse.fuseAge==0,"Breakwater fuse cannot be lit");
                    for (size_t tick=0;tick<2*fuse.fuse.size();++tick) fuse.before(replayGrid,approach,true);
                    const auto shortcut=replayGrid.solution(true);
                    check(fuse.spent && !replayGrid.edges[91][0] && shortcut && shortcut->size()<field.validatedRoute.size(),
                        "Breakwater blast does not open a shortcut");
                }
            }
        } catch (const std::exception& error) {
            std::wcerr << trapBoards[stage].name << L" failed validation\n";
            throw;
        }
    }
    check(trapCoverage==(Field::Oil|Field::Bomb|Field::Door|Field::Gun),"Custom levels omit a classic trap");
    std::cout << "Contact, blockers, protection, modifiers, hard boards, solver, mastery, shop and run format checks passed\n";
}
