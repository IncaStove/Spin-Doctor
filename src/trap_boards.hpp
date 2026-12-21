// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "field.hpp"

struct TrapBoard {
    const wchar_t* name;
    const wchar_t* note;
    std::array<std::string_view,9> rows;
    int fieldTraps;
    std::array<int,7> placedFuse{};
};
inline constexpr TrapBoard trapBoards[] = {
    {L"Oil Pan", L"Follow the green exit. If the oil wakes, take the upper ledge.",
     {"......o+ooooo.......",
      "...oooo..o..oooo+o..",
      "..oooo...o..oo...oo.",
      "..o....ooooo.o...oo.",
      "Sooooo+o...ooo..oooE",
      "..oo...o...o..ooo.o.",
      "...oo.oooooo.ooo+oo.",
      "....ooo..ooooo......",
      "........+oo........."}, Field::Oil},
    {L"Fuse Box", L"Touch the lighter to start the fuse. Leave the charge behind before it blows.",
     {"..+ooo........ooo+..",
      "..o.oooooo.oooo..o..",
      "..o...o.+ooo..oooo..",
      "ooo..oo..o....o..ooo",
      "Sooooo.ooo..ooo+oooE",
      "..o....o.o..o.o..o..",
      "..oo..oo.oooo.o.ooo.",
      "...oooo..o+o..ooo...",
      "....+o........o+o..."}, Field::Bomb},
    {L"Latch", L"Collect the gold peg. Brush the cyan switch to open the door.",
     {"....ooo+ooooo.......",
      "..ooo..o....oooo+o..",
      "..o.o..ooo+oo.o..oo.",
      "ooo.oo.o....o.o..oo.",
      "Soo..ooo....oooo..oE",
      "..ooo..o....o..o.oo.",
      "..o.o..oo1ooo..ooo..",
      "..+oooo..o.oo...o+..",
      "......oooooo........"}, Field::Door},
    {L"Crossing", L"Collect gold and watch the orange trigger. Steel stops a shot.",
     {"..ooo+o.....ooooo+..",
      "..o..ooo...oo.o..o..",
      "ooo....oo!oo..o.ooo.",
      "o.oooo.o...o....o.o.",
      "Soo..+ooo..oooooo.oE",
      "..o...o....o..o..oo.",
      "..ooooo..ooo..ooo...",
      "....o.oooo..oo!.o+..",
      "....+oo.1oooo......."}, Field::Gun},
    {L"Second Hand", L"Collect gold. Wait for the red hands to swing past before crossing.",
     {"..oooooooo..oo+oo...",
      "..o...o..oooo...oo..",
      "..o...o..o..o....oo.",
      "ooo.ooo..s..oo+oo.o.",
      "Soo.o..oo..oo...o.oE",
      "..ooo.o.o..o..soo.o.",
      "..o.+oo.oooo..o..oo.",
      "..ooo..o...oo.o...o.",
      ".......1oooo.ooo+oo."}, 0},
    {L"Sump", L"Take gold in the lower basin, then violet on the high ledge. Loop around the oil.",
     {"..o+ooo.....oooooo..",
      "..o...oooo+oo....oo.",
      "..ooo.o..o..o....o2.",
      "..o.ooo..s..ooo!ooo.",
      "Soo..o.oo..oo.o..ooE",
      ".oo..o..oooo..o..o..",
      "..ooooo..o.o..sooo..",
      "...o..o!oo.oo...o+..",
      "...+ooo1oo..ooooo..."}, Field::Oil | Field::Door},
    {L"Switchback", L"Gold first, then violet. The cyan switch moves the door. Orange fires the gun.",
     {"...oooo+....ooooo1..",
      ".ooo..ooo..oo....oo.",
      ".o....o.o..o.o+oo.o.",
      ".ooo..o.!ooo.o..o.o.",
      "Sooo.oo..o.ooo..o.oE",
      "...o.o...o.o...oo.o.",
      "..oo.ooo.ooo.s.oooo.",
      "..ooo..ooo..ooo..o..",
      "....2oo+......ooo+.."}, Field::Door | Field::Gun},
    {L"Last Light", L"Collect gold before violet. Slip through the amber gate and stay clear of the fuse.",
     {"..ooo+ooooo..ooooo..",
      "..o...o..ooo.o...o..",
      "ooo.ooo..s.o.o.oo+o.",
      "o.o.o..o...o.ooo..oo",
      "Soo.o..ooo!oo..o..oE",
      "..ooo.o..o..o.ooo.o.",
      "..o.o!o..o.oo.o..oo.",
      "..o...o.oooo..s..o2.",
      "..1oooo+o..ooooooo.."}, Field::Bomb | Field::Oil},
    {L"Counterbeat", L"Cross on the open beats. Use the peg above the bridge to wait.",
     {".oo+oo.........oooo.",
      ".ooooooo.....oooo+o.",
      "oooo.oooo..oooo.oooo",
      "ooooooooo+.ooooooooo",
      "SooooooooooooooooooE",
      ".ooooooo....ooooooo.",
      "..ooooo......ooooo..",
      "..ooooo......oo+oo..",
      "...ooo........ooo..."}, 0},
    {L"Breakwater", L"Light the fuse to clear the short crossing, or take the lower loop.",
     {".oooo..........oooo.",
      "ooo+oo.oo+...oooo+o.",
      "oooo.ooooooo.ooooooo",
      "oooooo.ooo.o.ooooooo",
      "SooooooooooooooooooE",
      ".oooooo..........ooo",
      "...o.............o..",
      "..oooooooooooooo+o..",
      "...ooo..oooo..oooo.."}, Field::Bomb, {47,48,49,50,51,71,91}},
};

// These are playable intersections, not enlarged copies of the 12 x 5 boards.
inline SpinGrid authoredGrid(int stage) {
    const auto& design=trapBoards[stage];
    SpinGrid grid(3,0,0,stage%10,-1,20,9);
    constexpr std::array<int,std::size(trapBoards)> beatMs{365,350,335,325,310,300,285,270,320,310};
    grid.speed=beatMs[stage];
    for(int y=0;y<grid.rows;y++) {
        if(design.rows[y].size()!=size_t(grid.columns))throw std::runtime_error("Invalid custom row");
        for(int x=0;x<grid.columns;x++) {
            int i=y*grid.columns+x;
            char c=design.rows[y][x];
            grid.peg[i]=c!='.';
            if(c=='!')grid.hazard[i]=(x+y)%4;
            if(c=='s')grid.sentinel[i]=(x+y)%4;
            if(c=='+')grid.bonus[i]=true;
            if(c=='1'||c=='2') {
                grid.key[i]=c-'0';
                grid.requiredKeys|=grid.key[i];
            }
        }
    }
    // A gate occupies an edge, never the dot that the player lands on.
    auto edge=[&](int x,int y,int d,int type){
        int at=y*grid.columns+x,next=grid.neighborAt(at,d);
        if(next<0||!grid.peg[at]||!grid.peg[next])throw std::runtime_error("Invalid gate position");
        grid.edge(at,d,type);
    };
    if(stage==3)edge(13,4,0,1);
    if(stage==4)edge(8,6,0,2);
    if(stage==5){edge(12,3,0,3);edge(5,6,0,1);}
    if(stage==6)edge(8,7,0,4);
    if(stage==7){edge(10,4,0,4);edge(4,2,0,1);}
    if(stage==8){edge(8,4,0,2);edge(10,4,0,4);}
    if(stage==9)edge(11,4,0,1);
    if (!grid.solution(true)) throw std::runtime_error("Trap board has no safe route");
    return grid;
}
