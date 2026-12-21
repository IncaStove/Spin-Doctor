// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

/** One geometry pass supplies both the painted tiles and native touch targets. */
final class HomeLayout {
    static final String[] names={"Ultimate Spin Doctor","Continue Ultimate","EMB Loop","Random Grid",
        "Hard Levels","Master","Game editions","Settings"};
    static final int[][] tiles={{0,1260,944,93},{0,1356,944,93},{0,1452,468,93},
        {477,1452,468,93},{0,1548,468,93},{477,1548,468,93},{0,1644,468,76},
        {477,1644,468,76},{0,1728,468,93}};
    static final int[] top={94,197,300,300,403,403,507,507};
    interface Surface {
        void sprite(int id,int sx,int sy,int sw,int sh,int x,int y,int width,int height);
        void frame(int width,int height,float scale);
    }
    static void paint(Surface out,int w,int h,boolean mastered) {
        float s=Math.min(w/1536f,h/684f),bg=Math.max(w/1536f,h/1024f);
        float dx=(w-1536*s)/2,dy=(h-684*s)/2;
        out.sprite(-2,0,0,1536,1024,Math.round((w-1536*bg)/2),Math.round((h-1024*bg)/2),
            Math.round(1536*bg),Math.round(1024*bg));
        out.frame(w,h,s);
        out.sprite(-1,1000,1028,336,286,Math.round(dx+158*s),Math.round(dy+181*s),Math.round(336*s),Math.round(286*s));
        for(int i=0;i<8;i++){
            int[] t=tiles[i==5 && mastered ? 8 : i];
            int left=i>=2 && i%2==1 ? 969 : 492;
            out.sprite(i,t[0],t[1],t[2],t[3],Math.round(dx+left*s),Math.round(dy+top[i]*s),
                Math.round(t[2]*s),Math.round(t[3]*s));
        }
    }
}
