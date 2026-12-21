#pragma once
#include "grid.hpp"

// SPDX-License-Identifier: GPL-2.0-or-later

/** Shared scene drawing, used by Android and the desktop visual check. */
struct BoardArt {
    struct Surface {
        virtual void line(float x, float y, float endX, float endY, float width, uint32_t color) = 0;
        virtual void disc(float x, float y, float radius, uint32_t color) = 0;
        virtual void ring(float x, float y, float radius, float width, uint32_t color) = 0;
        virtual ~Surface() = default;
    };
    static void paint(Surface& out, const SpinGrid& board, int state, const SpinGrid::Visited& visited, float step,
                      float x0, float y0, float fraction, float seconds, bool metallic = false) {
        int phase = SpinGrid::phase(state), arriving = (phase + 1) % SpinGrid::PERIOD;
        for (int i = 0; i < board.cells; i++) {
            float x = x0 + (i % board.columns) * step, y = y0 + (i / board.columns) * step;
            for (int dir = 0; dir < 2; dir++) {
                int next = board.neighborAt(i, dir);
                if (next < 0) continue;
                int edge = board.edges[i][dir];
                if (edge == 0) continue;
                float cx = x + (dir == 0 ? step * .5f : 0);
                float cy = y + (dir == 1 ? step * .5f : 0);
                float dx = dir == 1 ? step * .31f : 0;
                float dy = dir == 0 ? step * .31f : 0;
                bool closed = board.closed(i, dir, arriving);
                if (edge == 1) {
                    out.line(cx-dx,cy-dy,cx+dx,cy+dy, step*.10f, 0xff222a30);
                    out.line(cx-dx-1,cy-dy-1,cx+dx-1,cy+dy-1,step*.035f,0xffa3a9aa);
                    out.disc(cx-dx,cy-dy,step*.035f,0xffc6b484);
                    out.disc(cx+dx,cy+dy,step*.035f,0xffc6b484);
                } else {
                    uint32_t color = closed ? 0xffffb24b : 0xff516047;
                    if (closed) {
                        out.line(cx-dx,cy-dy,cx+dx,cy+dy,step*.14f,0xff39250c);
                        out.line(cx-dx,cy-dy,cx+dx,cy+dy,step*.045f,color);
                    }
                    out.disc(cx-dx,cy-dy,step*.065f,color);
                    out.disc(cx+dx,cy+dy,step*.065f,color);
                }
            }
        }
        for (int i = 0; i < board.cells; i++) {
            if (!board.peg[i]) continue;
            float x = x0 + (i % board.columns) * step, y = y0 + (i / board.columns) * step;
            bool armed = board.armed(i, arriving);
            bool large = board.columns>SpinGrid::WIDTH;
            bool bonus = board.bonus[i] && !visited[i];
            bool gold = (board.key[i] & ~SpinGrid::keys(state)) != 0;
            if (board.hazard[i] >= 0) {
                uint32_t color = armed ? 0xffff664c : 0xff663f34;
                if (armed) out.disc(x,y,step*.23f,0xff30100c);
                for (int n=0;n<8;n++) {
                    double angle = n * 3.14159265358979323846 / 4 + seconds*.7;
                    float ax=(float)std::cos(angle), ay=(float)std::sin(angle);
                    out.line(x+ax*step*.13f,y+ay*step*.13f,x+ax*step*.22f,y+ay*step*.22f,
                        step*.035f,color);
                }
            }
            if (gold || bonus) {
                uint32_t color = gold ? (board.key[i] == 2 ? 0xffbb94ff : 0xffffd36f) : 0xff76c7f5;
                float radius=step*(large ? (gold ? .29f : .245f) : (gold ? .22f : .17f));
                out.ring(x,y,radius,step*.025f,gold ? color : 0xff36799b);
                sparkle(out,x,y,radius,seconds + i*.31f,color,step*.035f);
            }
            if (board.inverter[i]) {
                out.ring(x,y,step*.24f,step*.035f,0xffbba1ff);
                for (int turn = 0; turn < 2; turn++) {
                    float sign = turn == 0 ? -1 : 1;
                    out.line(x-sign*step*.14f,y+sign*step*.16f,
                        x+sign*step*.14f,y+sign*step*.16f,step*.035f,0xffbba1ff);
                    out.line(x+sign*step*.14f,y+sign*step*.16f,
                        x+sign*step*.06f,y+sign*step*.08f,step*.035f,0xffbba1ff);
                }
            }
            if (i == board.exitCell) {
                bool unlocked = SpinGrid::keys(state) == board.requiredKeys;
                uint32_t color=unlocked ? 0xff85ffe1 : 0xff59736d;
                out.disc(x,y,step*.28f,0xff0c2621);
                out.ring(x,y,step*.23f,step*.035f,color);
                sparkle(out,x,y,step*.28f,seconds*1.7f,color,step*.035f);
            }
            uint32_t pegColor = !visited[i] ? 0xff9aacb8 : 0xff639b89;
            if (board.hazard[i] >= 0) pegColor = armed ? 0xffee4935 : 0xff81453a;
            else if (gold) pegColor = board.key[i] == 2 ? 0xffa774f1 : 0xffeeb839;
            else if (i == board.startCell || i == board.exitCell) pegColor = 0xff60c7aa;
            else if (large && bonus) pegColor=0xff339fe4;
            float radius=std::max(8.f, step * (gold ? .145f : .123f));
            if(large && (gold || bonus || i==board.exitCell))radius=step*(gold ? .218f : .192f);
            if (metallic) metalPeg(out,x,y,radius,pegColor);
            else orb(out,x,y,radius,pegColor,seconds+i);

        }
        for (int i=0;i<board.cells;i++) {
            if (board.sentinel[i] < 0) continue;
            float x=x0+(i%board.columns)*step, y=y0+(i/board.columns)*step;
            double angle=board.sentryAngle(i, phase+fraction)*3.14159265358979323846/2;
            float ex=x+(float)std::cos(angle)*step, ey=y+(float)std::sin(angle)*step;
            out.line(x,y,ex,ey,step*.13f,0xff381011);
            out.line(x,y,ex,ey,step*.045f,0xffff6656);
            out.disc(ex,ey,step*.075f,0xffffa37a);
            if (metallic) metalPeg(out,x,y,step*.15f,0xffe25442);
            else orb(out,x,y,step*.15f,0xffe25442,seconds+i);
            out.ring(x,y,step*.16f,step*.025f,0xfff09f7a);
        }
    }

    static void metalPeg(Surface& out,float x,float y,float radius,uint32_t color) {
        out.disc(x+radius*.62f,y+radius*.72f,radius*.94f,0xff090b0d);
        out.disc(x,y,radius,mix(color,0xff000000,.76f));
        out.disc(x-radius*.07f,y-radius*.10f,radius*.85f,mix(color,0xff000000,.20f));
        out.disc(x-radius*.12f,y-radius*.18f,radius*.65f,color);
        out.line(x-radius*.54f,y-radius*.25f,x-radius*.17f,y-radius*.59f,radius*.26f,0xfffaffff);
        out.disc(x+radius*.36f,y+radius*.46f,radius*.16f,mix(color,0xffffffff,.35f));
    }

    static void burst(Surface& out,float x,float y,float step,float progress) {
        const float radius=step*(.17f+.80f*progress);
        const uint32_t color=(uint32_t(255*(1-progress))<<24)|0xff8654;
        out.ring(x,y,radius,step*.045f,color);
        sparkle(out,x,y,radius,progress,color,step*.09f);
        sparkle(out,x,y,radius*.72f,progress+1,color,step*.07f);
    }

    static void orb(Surface& out, float x, float y, float radius, uint32_t color, float time) {
        out.disc(x+radius*.3f,y+radius*.4f,radius*1.1f,0xff080e13);
        out.disc(x,y,radius,mix(color,0xff000000,.65f));
        for (int layer=0;layer<7;layer++) {
            float t=layer/7.0f;
            out.disc(x-radius*.22f*t,y-radius*.24f*t,radius*(.90f-.09f*layer),
                mix(color,0xffeefaff,t*.45f));
        }
        out.disc(x-radius*.32f,y-radius*.34f,radius*.25f,0xffecfbff);
        out.disc(x-radius*.38f,y-radius*.40f,radius*.09f,0xffffffff);
        // A restrained reflected glint makes bonus and coloured pegs look polished.
        out.disc(x+radius*.4f,y+radius*.36f,radius*(.07f+.025f*(float)std::sin(time*1.8f)),
            mix(color,0xffffffff,.52f));
    }

    static uint32_t mix(uint32_t from,uint32_t to,float ratio) {
        int r=std::round((from>>16&255)*(1-ratio)+(to>>16&255)*ratio);
        int g=std::round((from>>8&255)*(1-ratio)+(to>>8&255)*ratio);
        int b=std::round((from&255)*(1-ratio)+(to&255)*ratio);
        return 0xff000000 | r<<16 | g<<8 | b;
    }

    static void sparkle(Surface& out,float x,float y,float radius,float phase,uint32_t color,float size) {
        for(int i=0;i<3;i++) {
            double a=phase+i*3.14159265358979323846*2/3;
            float sx=x+(float)std::cos(a)*radius, sy=y+(float)std::sin(a)*radius;
            out.line(sx-size,sy,sx+size,sy,size*.5f,color);
            out.line(sx,sy-size,sx,sy+size,size*.5f,color);
        }
    }
};
