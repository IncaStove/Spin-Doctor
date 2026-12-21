// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;
import android.app.Activity;
import android.graphics.*;
import android.view.View;
import android.widget.Button;
import android.widget.FrameLayout;
import java.io.IOException;
import org.spindoctor.desktop.MenuTheme;

final class ClockHome extends FrameLayout implements HomeLayout.Surface {
    private final Button[] buttons=new Button[8];
    private final Paint ink=new Paint(Paint.ANTI_ALIAS_FLAG|Paint.FILTER_BITMAP_FLAG);
    private final Rect src=new Rect(),dest=new Rect();
    private final Bitmap art;
    private Canvas canvas;
    private final ColorFilter dim=new LightingColorFilter(0xff949494,0);
    ClockHome(Activity owner, boolean resume, View.OnClickListener... actions) {
        super(owner);
        try {
            art=MenuTheme.artwork(owner);
        } catch(IOException e){throw new IllegalStateException(e);}
        setWillNotDraw(false);
        for(int i=0;i<8;i++){
            Button b=buttons[i]=new Button(owner);
            b.setContentDescription(HomeLayout.names[i]);
            b.setBackground(null);
            b.setStateListAnimator(null);
            b.setMinWidth(0); b.setMinHeight(0); b.setPadding(0,0,0,0);
            b.setOnClickListener(actions[i]);
            b.setOnFocusChangeListener((v,f)->invalidate());
            b.setOnTouchListener((v,event)->{postInvalidateOnAnimation();return false;});
            addView(b,new LayoutParams(1,1));
        }
        buttons[1].setEnabled(resume);
        refresh();
    }
    @Override public void onWindowFocusChanged(boolean focused){
        super.onWindowFocusChanged(focused);
        if(focused) refresh();
    }
    void refresh(){
        boolean unlocked=getContext().getSharedPreferences("native-progress",0).getInt("bosses",0)>=RunProgress.MASTERY_BOSS;
        buttons[5].setEnabled(unlocked);
        buttons[5].setContentDescription(unlocked?"Master":"Master. Clear 21 bosses to unlock");
        invalidate();
    }
    @Override protected void onLayout(boolean changed,int l,int t,int r,int b){
        HomeLayout.paint(this,r-l,b-t,buttons[5].isEnabled());
    }
    @Override protected void onDraw(Canvas c){
        canvas=c;
        HomeLayout.paint(this,getWidth(),getHeight(),buttons[5].isEnabled());
        canvas=null;
    }
    public void sprite(int id,int sx,int sy,int sw,int sh,int x,int y,int w,int h){
        if(canvas==null){
            if(id>=0)buttons[id].layout(x,y,x+w,y+h);
            return;
        }
        src.set(sx,sy,sx+sw,sy+sh);dest.set(x,y,x+w,y+h);
        ink.setColorFilter(id==1 && !buttons[1].isEnabled()?dim:null);
        canvas.drawBitmap(art,src,dest,ink);
        ink.setColorFilter(null);
        if(id>=0 && buttons[id].isEnabled() && (buttons[id].isFocused() || buttons[id].isPressed())){
            float s=w/(float)sw;
            ink.setColor(MenuTheme.GOLD);ink.setStyle(Paint.Style.STROKE);ink.setStrokeWidth(2.7f*s);
            canvas.drawRoundRect(x+4*s,y+4*s,x+w-4*s,y+h-4*s,9*s,9*s,ink);
            ink.setStyle(Paint.Style.FILL);
        }
    }
    public void frame(int w,int h,float s){
        if(canvas!=null) MenuTheme.frame(canvas,ink,w,h,s);
    }
}
