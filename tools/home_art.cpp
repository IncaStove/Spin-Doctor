// SPDX-License-Identifier: GPL-2.0-or-later
// Generate the shared home-screen sprite sheet from the supplied landscape artwork.
// Run from project root. No game data or fonts needed at runtime.
#define NOMINMAX
#include <windows.h>
#include <gdiplus.h>
#include <cmath>
#include <vector>
using namespace Gdiplus;
int main() {
 GdiplusStartupInput startup; ULONG_PTR token;
 if(GdiplusStartup(&token,&startup,nullptr)!=Ok)return 1;
 {
 Bitmap ref(L"assets/menu_reference.png");
 if(ref.GetWidth()!=1536 || ref.GetHeight()!=684)return 2;
 Bitmap atlas(1536,1836,PixelFormat32bppARGB);
 Graphics g(&atlas);g.Clear(Color(0));
 g.SetSmoothingMode(SmoothingModeAntiAlias);
 g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
 auto text=[&](const wchar_t* s,float x,float y,float size,int style,UINT color) {
  Font f(L"Georgia",size,style,UnitPixel);
  StringFormat fmt;fmt.SetAlignment(StringAlignmentCenter);fmt.SetLineAlignment(StringAlignmentCenter);
  SolidBrush b{Color(color)};g.DrawString(s,-1,&f,PointF(x,y),&fmt,&b);
 };
 // Center-crop this dial vertically for different landscape aspect ratios.
 GraphicsPath bg; bg.AddEllipse(-400,-230,2336,1484);
 PathGradientBrush vignette(&bg);
 vignette.SetCenterColor(Color(0xff301d10));Color edge(0xff090603);int count=1;
 vignette.SetSurroundColors(&edge,&count);vignette.SetCenterPoint(PointF(768,512));
 g.FillRectangle(&vignette,0,0,1536,1024);
 Pen rim(Color(0xff4a371c),4), tick(Color(0xff49341c),2), hair(Color(0xff392613),1);
 g.DrawEllipse(&rim,344,88,848,848);g.DrawEllipse(&hair,380,124,776,776);
 const wchar_t* nums[]={L"XII",L"I",L"II",L"III",L"IV",L"V",L"VI",L"VII",L"VIII",L"IX",L"X",L"XI"};
 for(int i=0;i<60;i++){
  float a=i*3.14159265f/30, x=std::sin(a),y=-std::cos(a),r=i%5?401:389;
  g.DrawLine(i%5?&hair:&tick,768+r*x,512+r*y,768+422*x,512+422*y);
  if(i%5==0)text(nums[i/5],768+344*x,512+344*y,44,FontStyleBold,0xff402e1c);
 }
 // Wooden dial, lettering and ornament occupy their own transparent sprite.
 Bitmap clock(L"assets/spin_art.png");
 if(clock.GetWidth()!=1254) return 4;
 ImageAttributes key;key.SetColorKey(Color(0xff000000),Color(0xff0c0c0c));
 g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
 g.DrawImage(&clock,Rect(1068,1032,204,204),0,0,1254,1254,UnitPixel,&key);
 g.SetInterpolationMode(InterpolationModeBilinear);
 text(L"Spin Doctor",1169,1262,45,3,0xff582a08);text(L"Spin Doctor",1168,1259,45,3,0xffffba4b);
 LinearGradientBrush rule(Point(1006,0),Point(1330,0),Color(0),Color(0));
 Color colors[]={Color(0x00ffba4b),Color(0xffffba4b),Color(0x00ffba4b)};REAL stops[]={0,.5f,1};
 rule.SetInterpolationColors(colors,stops,3);g.FillRectangle(&rule,1006,1301,324,2);
 Point diamond[]={{1161,1302},{1168,1295},{1175,1302},{1168,1309}};g.FillPolygon(&rule,diamond,4);
 auto tile=[&](int sx,int sy,int w,int h,int dx,int dy){
  GraphicsPath path;int d=26;
  path.AddArc(dx,dy,d,d,180,90);path.AddArc(dx+w-d,dy,d,d,270,90);
  path.AddArc(dx+w-d,dy+h-d,d,d,0,90);path.AddArc(dx,dy+h-d,d,d,90,90);path.CloseFigure();
  g.SetClip(&path);g.DrawImage(&ref,Rect(dx,dy,w,h),sx,sy,w,h,UnitPixel);g.ResetClip();
 };
 tile(492,94,944,93,0,1260);tile(492,197,944,93,0,1356);
 tile(492,300,468,93,0,1452);tile(969,300,468,93,477,1452);
 tile(492,403,468,93,0,1548);tile(969,403,468,93,477,1548);
 tile(492,507,468,76,0,1644);tile(969,507,468,76,477,1644);
 // Alternatives for unlocked Master and the standalone edition.
 auto extra=[&](int dx,const wchar_t* caption,const wchar_t* subtitle){
  tile(492,403,468,93,dx,1728);
  LinearGradientBrush fill(Point(0,1736),Point(0,1813),Color(0xff432a17),Color(0xff25160d));
  g.FillRectangle(&fill,dx+12,1737,444,75);
  text(caption,dx+234,1762,26,1,0xfff6ebce);text(subtitle,dx+234,1791,19,3,0xfff6ebce);
 };
 extra(0,L"Master",L"Custom endless runs");
 UINT n=0,sz=0;GetImageEncodersSize(&n,&sz);std::vector<BYTE> buf(sz);
 auto codecs=reinterpret_cast<ImageCodecInfo*>(buf.data());GetImageEncoders(n,sz,codecs);
 for(UINT i=0;i<n;i++)if(!wcscmp(codecs[i].MimeType,L"image/png"))
  if(atlas.Save(L"assets/home.png",&codecs[i].Clsid,nullptr)!=Ok)return 3;
 }
 GdiplusShutdown(token);
}
