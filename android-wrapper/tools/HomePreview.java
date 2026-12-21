// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;
import java.awt.*;
import java.awt.image.BufferedImage;
import java.io.*;
import javax.imageio.ImageIO;
public final class HomePreview implements HomeLayout.Surface {
    BufferedImage atlas,frame;
    Graphics2D g;
    boolean resume;
    Rectangle[] bounds=new Rectangle[8];
    public void sprite(int id,int sx,int sy,int sw,int sh,int x,int y,int w,int h) {
        if(id>=0) {
            Rectangle b=bounds[id]=new Rectangle(x,y,w,h);
            if(!new Rectangle(frame.getWidth(),frame.getHeight()).contains(b))throw new AssertionError("out of bounds");
            for(int j=0;j<id;j++)if(bounds[j].intersects(b))throw new AssertionError("overlap");
        }
        g.drawImage(atlas,x,y,x+w,y+h,sx,sy,sx+sw,sy+sh,null);
        if(id==1&&!resume){
            g.setColor(new Color(0x6b000000,true));
            g.fillRoundRect(x,y,w,h,26*w/sw,26*w/sw);
        }
    }
    public void frame(int w,int h,float s){
        for(int d:new int[]{10,18}){
            int pos=Math.round(d*s);
            g.setStroke(new BasicStroke(d==10?2*s:s));g.setColor(new Color(d==10?0x866936:0x4e3a1c));
            g.drawRect(pos,pos,w-2*pos,h-2*pos);
        }
        g.setColor(new Color(0x987437));int p=Math.round(10*s),r=Math.round(4*s);
        for(int x:new int[]{p,w-p})for(int y:new int[]{p,h-p})g.fillOval(x-r,y-r,r*2,r*2);
    }
    void render(int w,int h,boolean master,String file) throws IOException {
        frame=new BufferedImage(w,h,BufferedImage.TYPE_INT_RGB);g=frame.createGraphics();
        g.setRenderingHint(RenderingHints.KEY_INTERPOLATION,RenderingHints.VALUE_INTERPOLATION_BILINEAR);
        g.setRenderingHint(RenderingHints.KEY_ANTIALIASING,RenderingHints.VALUE_ANTIALIAS_ON);
        HomeLayout.paint(this,w,h,master);g.dispose();
        if(file!=null)ImageIO.write(frame,"png",new File(file));
    }
    public static void main(String[] args)throws IOException {
        HomePreview p=new HomePreview();
        p.atlas=ImageIO.read(new File("assets/home.png"));
        p.render(1280,720,false,null);
        p.render(1536,684,false,"screenshots/review/Android.png");
        p.resume=true;
        p.render(2400,1080,false,null);
        p.render(1920,1080,true,null);
        p.render(1024,768,false,null);
        System.out.println("Android layout bounds and overlap checks passed");
    }
}
