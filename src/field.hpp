// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "grid.hpp"

// Standalone 1.4 field mechanics recovered from the APK's FieldHazards methods.
struct Field {
    enum Kind { Oil=1, Bomb=2, Door=4, Gun=8 };
    struct Drop { int cell, age=-1; };
    struct Shot { int cell, direction, previous=-1; };
    int columns=SpinGrid::WIDTH, rows=SpinGrid::HEIGHT;
    int kinds=0, oil=-1, bomb=-1, lighter=-1, button=-1, door=-1, doorDirection=0;
    int gun=-1, trigger=-1, gunDirection=0;
    int beat=0, blast=0, fuseAge=-1, contact=-1, lastButton=-1, lastTrigger=-1;
    bool doorOpen=false, doorDestroyed=false, spent=false;
    std::vector<int> fuse;
    std::vector<Drop> drops;
    std::vector<Shot> shots;
    std::vector<int> validatedRoute;

    int distance(int a,int b) const { return std::abs(a%columns-b%columns)+std::abs(a/columns-b/columns); }
    bool closedDoor(int cell,int direction) const {
        return door>=0 && !doorOpen && !doorDestroyed &&
            ((cell==door && direction==doorDirection) ||
             (cell==SpinGrid::neighborIn(door,doorDirection,columns,rows) && direction==(doorDirection+2)%4));
    }
    int spark() const {
        return fuseAge>=2 && size_t(fuseAge/2)<fuse.size() ? fuse[fuseAge/2] : -1;
    }
    void explode(SpinGrid& grid) {
        blast=2;
        fuseAge=-2;
        spent=true;
        for (int i=0;i<grid.cells;++i) if (distance(i,bomb)<=1) {
            grid.hazard[i]=grid.sentinel[i]=-1;
            for (int d=0;d<4;++d) grid.edge(i,d,0);
            for (auto& drop : drops) if (drop.cell==i) drop.cell=-1;
            if (door>=0 && (i==door || i==grid.neighborAt(door,doorDirection))) doorDestroyed=true;
        }
    }
    void before(SpinGrid& grid,int state,bool turn) {
        const int cell=SpinGrid::cell(state), phase=SpinGrid::phase(state);
        auto blocked=[&](int at,int direction) { return grid.closed(at,direction,phase) || closedDoor(at,direction); };
        if (turn) {
            ++beat;
            if (blast>0) --blast;
            for (auto& shot : shots) {
                shot.previous=shot.cell;
                shot.cell=blocked(shot.cell,shot.direction) ? -1 : grid.neighborAt(shot.cell,shot.direction);
            }
            std::erase_if(shots,[](const Shot& shot) { return shot.cell<0; });
            const auto count=drops.size();
            for (size_t i=0;i<count;++i) {
                auto& drop=drops[i];
                if (drop.age<0 || drop.cell<0 || ++drop.age%4) continue;
                int closest=drop.cell, best=distance(closest,cell);
                for (int j=0;j<4;++j) {
                    int d=(beat/4+j+int(i))%4;
                    const int next=grid.neighborAt(drop.cell,d);
                    if (next>=0 && grid.peg[next] && !blocked(drop.cell,d) && distance(next,cell)<best) {
                        closest=next;
                        best=distance(next,cell);
                    }
                }
                drop.cell=closest;
                if (drop.age%20==0 && drops.size()<3) {
                    const int d=(beat+int(i))%4, next=grid.neighborAt(drop.cell,d);
                    if (next>=0 && grid.peg[next] && !blocked(drop.cell,d)) drops.push_back({next,4});
                }
            }
            if (fuseAge>=0 && size_t(++fuseAge)>=2*fuse.size()) explode(grid);
        }
        const int d=(SpinGrid::angle(state)+(turn ? SpinGrid::direction(state) : 0)+4)%4;
        contact=grid.neighborAt(cell,d);
        if (contact<0 || grid.closed(cell,d,(phase+turn)%4) || closedDoor(cell,d)) {
            contact=-1;
            return;
        }
        for (auto& drop : drops) if (drop.age<0 && drop.cell==contact) drop.age=0;
        if (contact==lighter && bomb>=0 && fuseAge<0 && !spent) fuseAge=0;
        if (contact==button && door>=0 && !doorDestroyed && lastButton!=beat) {
            doorOpen=!doorOpen;
            lastButton=beat;
        }
        if (contact==trigger && gun>=0 && lastTrigger!=beat) {
            if (shots.size()<12) shots.push_back({gun,gunDirection});
            lastTrigger=beat;
        }
    }
    bool hits(int from,int to) const {
        const int cell=SpinGrid::cell(to);
        for (const auto& drop : drops) if (drop.age>=2 && drop.cell==cell) return true;
        if (blast>0 && bomb>=0 && distance(cell,bomb)<=1) return true;
        const int flame=spark();
        if (flame>=0 && (flame==cell || flame==contact)) return true;
        for (const auto& shot : shots)
            if (shot.cell==cell || shot.cell==contact || (shot.previous==cell && shot.cell==SpinGrid::cell(from)))
                return true;
        return false;
    }
    int transition(SpinGrid& grid,int state,int action,bool protect,bool turn) {
        before(grid,state,turn);
        const bool block=door>=0 && !doorOpen && !doorDestroyed;
        const int original=block ? grid.edges[door][doorDirection] : 0;
        if (block) grid.edge(door,doorDirection,1);
        const int safe=grid.step(state,action,true,false,turn);
        const int ordinary=protect ? safe : grid.step(state,action,false,false,turn);
        if (block) grid.edge(door,doorDirection,original);
        forcedResult=safe;
        return !protect && (ordinary<0 || hits(state,safe)) ? -1 : safe;
    }
    int forcedResult=-1;
    static std::optional<Field> generate(const SpinGrid& grid,uint64_t seed,int tier,int lifeCell,int required=0) {
        const auto route=grid.solution(true,lifeCell);
        if (!route) return {};
        JavaRandom random(seed^7199093790765466335ULL);
        int kinds=required;
        if (!kinds) {
            const int kind=random.nextInt(6)-2;
            if (kind<0) return {};
            kinds=1<<kind;
            if (tier>=1 && random.nextInt(4)==0) kinds|=1<<random.nextInt(4);
        }
        for (int attempt=0;attempt<(required ? 150 : 12);++attempt) {
            Field field;
            field.kinds=kinds;
            field.columns=grid.columns;
            field.rows=grid.rows;
            if (!field.place(grid,random,lifeCell,required ? 4 : 0)) continue;
            if (field.oil>=0) field.drops.push_back({field.oil});
            SpinGrid copy=grid;
            Field probe=field;
            int state=grid.initialState();
            for (int action : *route) {
                if (action>=4) state=copy.reverseInput(state);
                state=probe.transition(copy,state,action%4,false,true);
                if (state<0) break;
            }
            if (copy.clears(state)) {
                field.validatedRoute=*route;
                return field;
            }
        }
        return {};
    }
    std::wstring hint() const {
        std::wstring text;
        if (kinds&Oil) text+=L"Oil wakes when your hand passes it and drips between pegs. ";
        if (kinds&Bomb) text+=L"Touch a lighter to start the fuse. Avoid the spark and blast. ";
        if (kinds&Door) text+=L"The cyan switch opens and closes its door. ";
        if (kinds&Gun) text+=L"The orange trigger fires the matching gun. Walls stop its shots.";
        return text;
    }
private:
    bool place(const SpinGrid& grid,JavaRandom& random,int lifeCell,int openingColumns) {
        auto pick=[&] {
            int found=-1, count=0;
            for (int i=0;i<grid.cells;++i) {
                if (i%columns<openingColumns || !grid.peg[i] || i==grid.startCell || i==grid.exitCell || i==lifeCell || grid.key[i] || (openingColumns && grid.bonus[i])
                    || grid.hazard[i]>=0 || grid.sentinel[i]>=0 || i==oil || i==bomb || i==lighter || i==button
                    || i==door || i==gun || i==trigger) continue;
                if (random.nextInt(++count)==0) found=i;
            }
            return found;
        };
        if (kinds&Oil) oil=pick();
        if (kinds&Bomb) {
            bomb=pick();
            lighter=pick();
            if (bomb<0 || lighter<0) return false;
            for (int at=lighter;;) {
                fuse.push_back(at);
                if (at==bomb) break;
                int d=at%columns!=bomb%columns
                    ? (at%columns<bomb%columns ? 0 : 2)
                    : (at/columns<bomb/columns ? 1 : 3);
                at=grid.neighborAt(at,d);
            }
            if (fuse.size()<3 || fuse.size()>8) return false;
        }
        if (kinds&Door) {
            button=pick();
            for (int attempt=0;attempt<30;++attempt) {
                const int a=pick(), d=random.nextInt(2);
                if (a<0) break;
                const int b=grid.neighborAt(a,d);
                if (b>=0 && grid.peg[b] && !grid.edges[a][d]) {
                    door=a;
                    doorDirection=d;
                    break;
                }
            }
            if (button<0 || door<0) return false;
        }
        if (kinds&Gun) {
            gun=pick();
            trigger=pick();
            gunDirection=random.nextInt(4);
            if (gun<0 || trigger<0) return false;
        }
        return !(kinds&Oil) || oil>=0;
    }
};
