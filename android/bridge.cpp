// SPDX-License-Identifier: GPL-2.0-or-later
#include <jni.h>
#include <memory>
#include <bit>
#include "board_art.hpp"
#include "run.hpp"
#include "trap_boards.hpp"
#include "ultimate_disc.hpp"

namespace {
BoardSession& board(jlong handle) { return *reinterpret_cast<BoardSession*>(handle); }
struct Frame : BoardArt::Surface {
    std::vector<jint> commands;
    void add(int op,float x,float y,float a,float b,float width,uint32_t color) {
        commands.insert(commands.end(),{op,std::bit_cast<jint>(x),std::bit_cast<jint>(y),
            std::bit_cast<jint>(a),std::bit_cast<jint>(b),std::bit_cast<jint>(width),static_cast<jint>(color)});
    }
    void line(float x,float y,float ex,float ey,float width,uint32_t color) override { add(0,x,y,ex,ey,width,color); }
    void disc(float x,float y,float radius,uint32_t color) override { add(1,x,y,radius,0,0,color); }
    void ring(float x,float y,float radius,float width,uint32_t color) override { add(2,x,y,radius,0,width,color); }
};
jstring string(JNIEnv* env,const wchar_t* text) {
    std::u16string result;
    for (;*text;++text) result.push_back(static_cast<char16_t>(*text));
    return env->NewString(reinterpret_cast<const jchar*>(result.data()),result.size());
}
}

extern "C" JNIEXPORT void JNICALL Java_org_spindoctor_GameArchive_readUltimateIso(
    JNIEnv* env,jclass,jstring input,jobject files) {
    const char* name=env->GetStringUTFChars(input,nullptr);
    if (!name) return;
    try {
        const std::filesystem::path path(name);
        env->ReleaseStringUTFChars(input,name);
        name=nullptr;
        const auto contents=readUltimateDisc(path);
        const auto type=env->GetObjectClass(files);
        if (!type) return;
        const auto put=env->GetMethodID(type,"put","(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;");
        if (!put) return;
        for (const auto& [filename,data] : contents) {
            auto key=env->NewStringUTF(filename.c_str());
            if (!key) return;
            auto bytes=env->NewByteArray(jsize(data.size()));
            if (!bytes) return;
            env->SetByteArrayRegion(bytes,0,jsize(data.size()),reinterpret_cast<const jbyte*>(data.data()));
            if (env->ExceptionCheck()) return;
            env->CallObjectMethod(files,put,key,bytes);
            if (env->ExceptionCheck()) return;
            env->DeleteLocalRef(key);
            env->DeleteLocalRef(bytes);
        }
    } catch (const std::exception& error) {
        if (name) env->ReleaseStringUTFChars(input,name);
        env->ThrowNew(env->FindClass("java/io/IOException"),error.what());
    }
}

extern "C" JNIEXPORT jlong JNICALL Java_org_spindoctor_desktop_CustomActivity_create(JNIEnv* env,jclass,jint stage) {
    try {
        if (stage<0 || stage>=int(std::size(trapBoards))) throw std::runtime_error("Unknown level");
        Run run{HARD,0,stage};
        run.authored=true;
        return reinterpret_cast<jlong>(new BoardSession(run));
    } catch (const std::exception& error) {
        env->ThrowNew(env->FindClass("java/lang/IllegalStateException"),error.what());
        return 0;
    }
}
extern "C" JNIEXPORT void JNICALL Java_org_spindoctor_desktop_CustomActivity_destroy(JNIEnv*,jclass,jlong handle) {
    delete reinterpret_cast<BoardSession*>(handle);
}
extern "C" JNIEXPORT jint JNICALL Java_org_spindoctor_desktop_CustomActivity_levelCount(JNIEnv*,jclass) {
    return std::size(trapBoards);
}
extern "C" JNIEXPORT jstring JNICALL Java_org_spindoctor_desktop_CustomActivity_name(JNIEnv* env,jclass,jint stage) {
    return string(env,trapBoards[stage].name);
}
extern "C" JNIEXPORT jstring JNICALL Java_org_spindoctor_desktop_CustomActivity_note(JNIEnv* env,jclass,jint stage) {
    return string(env,trapBoards[stage].note);
}
extern "C" JNIEXPORT void JNICALL Java_org_spindoctor_desktop_CustomActivity_resumeBoard(JNIEnv*,jclass,jlong handle,jlong now,jlong paused) {
    board(handle).resume(now,paused);
}
extern "C" JNIEXPORT void JNICALL Java_org_spindoctor_desktop_CustomActivity_press(JNIEnv*,jclass,jlong handle,jint action,jlong now) {
    if (action>=1 && action<=4) board(handle).press(action,now);
}
extern "C" JNIEXPORT jint JNICALL Java_org_spindoctor_desktop_CustomActivity_tick(JNIEnv*,jclass,jlong handle,jint buttons,jlong now) {
    std::array<bool,6> held{};
    for (int i=1;i<=4;++i) held[i]=(buttons&(1<<i))!=0;
    auto& game=board(handle);
    game.tick(now,held);
    return game.cleared ? 1 : game.lost ? -1 : 0;
}
extern "C" JNIEXPORT jint JNICALL Java_org_spindoctor_desktop_CustomActivity_keys(JNIEnv*,jclass,jlong handle) {
    auto& game=board(handle);
    return std::popcount(unsigned(SpinGrid::keys(game.position)));
}
extern "C" JNIEXPORT jint JNICALL Java_org_spindoctor_desktop_CustomActivity_requiredKeys(JNIEnv*,jclass,jlong handle) {
    return std::popcount(unsigned(board(handle).grid.requiredKeys));
}
extern "C" JNIEXPORT void JNICALL Java_org_spindoctor_desktop_CustomActivity_setTempo(JNIEnv*,jclass,jlong handle,jint tempo) {
    board(handle).tempo=std::clamp(int(tempo),0,2);
}
extern "C" JNIEXPORT jint JNICALL Java_org_spindoctor_desktop_CustomActivity_score(JNIEnv*,jclass,jlong handle) {
    const auto& game=board(handle);
    return std::min(4,game.grid.bonusCount(game.visited))*1000;
}
extern "C" JNIEXPORT jintArray JNICALL Java_org_spindoctor_desktop_CustomActivity_scene(JNIEnv* env,jclass,jlong handle,jlong now,jboolean playing) {
    auto& game=board(handle);
    Frame p;
    p.commands.reserve(7500);
    const float step=std::min({80.f,900.f/(game.grid.columns-1),400.f/(game.grid.rows-1)});
    const float x=(1000-step*(game.grid.columns-1))/2, y=312-step*(game.grid.rows-1)/2;
    auto cx=[&](int cell) { return x+cell%game.grid.columns*step; };
    auto cy=[&](int cell) { return y+cell/game.grid.columns*step; };
    const float fraction=playing ? std::clamp(1.f-float(double(game.nextTick)-double(now))/game.interval(now),0.f,1.f) : 0.f;
    BoardArt::paint(p,game.grid,game.position,game.visited,step,x,y,fraction,float(now%100000)/1000,true);
    if (game.field) {
        const auto& field=*game.field;
        for (const auto drop : field.drops) if (drop.cell>=0) {
            const auto a=cx(drop.cell),b=cy(drop.cell);
            p.disc(a,b+1,12,0xff55395f);
            p.disc(a-8,b+6,5,0xff55395f);
            p.disc(a+9,b-5,5,0xff55395f);
            p.line(a-4,b-2,a+2,b-4,2,drop.age<0 ? 0xffb48aa9 : 0xffd99adc);
        }
        if (!field.spent && field.bomb>=0) {
            for (size_t i=1;i<field.fuse.size();++i)
                p.line(cx(field.fuse[i-1]),cy(field.fuse[i-1]),cx(field.fuse[i]),cy(field.fuse[i]),2,0xffc59d60);
            const auto lx=cx(field.lighter),ly=cy(field.lighter),bx=cx(field.bomb),by=cy(field.bomb);
            p.line(lx,ly-3,lx,ly+6,8,0xff8c6735);
            p.line(lx,ly-5,lx+3,ly-11,3,0xffffd663);
            p.disc(bx,by,12,0xffa13f28);
            p.ring(bx,by,12,2,0xfff0895f);
            p.disc(bx-4,by-4,3,0xffffba8c);
            p.line(bx+6,by-8,bx+11,by-13,2,0xffe5a85f);
        }
        if (field.spark()>=0) p.disc(cx(field.spark()),cy(field.spark()),5,0xfffff6d2);
        if (field.blast>0) p.ring(cx(field.bomb),cy(field.bomb),step,4,0xffffa04c);
        if (field.button>=0) {
            const auto a=cx(field.button), b=cy(field.button);
            p.disc(a,b,9,0xff201d1c);
            p.ring(a,b,9,2,0xff73d2cc);
            p.line(a-3,b-5,a-3,b+5,2,0xff73d2cc);
            p.line(a+3,b-5,a+3,b+5,2,0xff73d2cc);
        }
        if (field.door>=0 && !field.doorDestroyed) {
            const auto a=cx(field.door),b=cy(field.door);
            const uint32_t color=field.doorOpen ? 0xff435f5b : 0xff73f2ed;
            if (field.doorDirection==0) p.line(a+step/2,b-19,a+step/2,b+19,5,color);
            else p.line(a-19,b+step/2,a+19,b+step/2,5,color);
        }
        if (field.trigger>=0) {
            const auto a=cx(field.trigger),b=cy(field.trigger);
            p.disc(a,b,9,0xff201d1c);
            p.ring(a,b,9,2,0xffe29b58);
            p.disc(a,b,4,0xffe29b58);
        }
        if (field.gun>=0) {
            constexpr int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
            const auto a=cx(field.gun),b=cy(field.gun);
            const int vx=dx[field.gunDirection],vy=dy[field.gunDirection];
            p.disc(a,b,9,0xff5b4634);
            p.ring(a,b,8,2,0xffba8c59);
            p.line(a,b,a+16*vx,b+16*vy,9,0xff9b7050);
            p.line(a+14*vx,b+14*vy,a+19*vx,b+19*vy,5,0xffd9ac70);
        }
        for (const auto shot : field.shots) p.disc(cx(shot.cell),cy(shot.cell),5,0xffffbc63);
    }
    const int cell=SpinGrid::cell(game.position);
    const auto px=cx(cell),py=cy(cell);
    const double angle=(SpinGrid::angle(game.position)+SpinGrid::direction(game.position)*fraction)*1.57079632679;
    const float fx=px+float(std::cos(angle))*step,fy=py+float(std::sin(angle))*step;
    if (game.lost) BoardArt::burst(p,px,py,step,std::clamp(float(now-game.lostAt)/450,0.f,1.f));
    else {
        p.line(px,py,fx,fy,12,0xff17473e);
        p.line(px,py,fx,fy,5.33f,0xffeafffb);
        p.disc(px,py,step*.13f,0xffeafffb);
    }
    auto output=env->NewIntArray(p.commands.size());
    if (output) env->SetIntArrayRegion(output,0,p.commands.size(),p.commands.data());
    return output;
}
