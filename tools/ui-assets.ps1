# Draws the fonts, the pointer and the signs of the interface out of the fonts of Windows.
#   pwsh tools/ui-assets.ps1 -Out <gamedata>
param([Parameter(Mandatory)][string]$Out)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$refs=@([Drawing.Bitmap].Assembly.Location,[Drawing.Color].Assembly.Location,[Drawing.Rectangle].Assembly.Location,[object].Assembly.Location,[Collections.Generic.List[int]].Assembly.Location,[Text.StringBuilder].Assembly.Location,[Linq.Enumerable].Assembly.Location,[Math].Assembly.Location,[Runtime.InteropServices.Marshal].Assembly.Location) | Select-Object -Unique
Add-Type -ReferencedAssemblies ($refs+@('System.Runtime','System.Collections','System.Runtime.InteropServices','System.Text.Encoding.CodePages','System.Private.Windows.GdiPlus','System.Private.Windows.Core','System.Console')) -CompilerOptions '/unsafe','/nowarn:CA1416' -TypeDefinition @'
using System;using System.IO;using System.Drawing;using System.Drawing.Drawing2D;using System.Drawing.Imaging;using System.Drawing.Text;using System.Text;using System.Collections.Generic;
public static class Ui{
 public static byte[] Pixels(Bitmap b){var d=b.LockBits(new Rectangle(0,0,b.Width,b.Height),ImageLockMode.ReadOnly,PixelFormat.Format32bppArgb);var p=new byte[b.Width*b.Height*4];System.Runtime.InteropServices.Marshal.Copy(d.Scan0,p,0,p.Length);b.UnlockBits(d);return p;}
 static byte[] Half(byte[] p,int w,int h){int W=Math.Max(1,w/2),H=Math.Max(1,h/2);var o=new byte[W*H*4];for(int y=0;y<H;y++)for(int x=0;x<W;x++){int a=0,r=0,g=0,b=0;for(int k=0;k<4;k++){int q=(Math.Min(h-1,y*2+(k>>1))*w+Math.Min(w-1,x*2+(k&1)))*4,A=p[q+3];a+=A;b+=p[q]*A;g+=p[q+1]*A;r+=p[q+2]*A;}int t=(y*W+x)*4;o[t+3]=(byte)(a/4);int m=Math.Max(a,1);o[t]=(byte)(b/m);o[t+1]=(byte)(g/m);o[t+2]=(byte)(r/m);if(a==0)o[t]=o[t+1]=o[t+2]=255;}return o;}
 public static void Dds(byte[] p,int w,int h,string file,bool mips){Directory.CreateDirectory(Path.GetDirectoryName(file));using var f=new BinaryWriter(File.Create(file));int n=1;if(mips)for(int s=Math.Max(w,h);s>1;s/=2)n++;
  f.Write(0x20534444);f.Write(124);f.Write(0x2100F);f.Write(h);f.Write(w);f.Write(w*4);f.Write(0);f.Write(n);for(int i=0;i<11;i++)f.Write(0);f.Write(32);f.Write(0x41);f.Write(0);f.Write(32);f.Write(0xff0000);f.Write(0xff00);f.Write(0xff);f.Write(0xff000000u);f.Write(mips?0x401008:0x1000);for(int i=0;i<4;i++)f.Write(0);
  for(int i=0;i<n;i++){f.Write(p);if(i<n-1){p=Half(p,w,h);w=Math.Max(1,w/2);h=Math.Max(1,h/2);}}}
 public static void Save(Bitmap b,string file,bool mips){Dds(Pixels(b),b.Width,b.Height,file,mips);}
 // Small capitals: small letters are capitals of a lesser size, as in the name of the project.
 public static void Font(string family,int style,float px,bool caps,int side,string file){Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);var cp=Encoding.GetEncoding(1251);
  using var b=new Bitmap(side,side,PixelFormat.Format32bppArgb);using var g=Graphics.FromImage(b);g.TextRenderingHint=TextRenderingHint.AntiAliasGridFit;g.SmoothingMode=SmoothingMode.AntiAlias;
  using var big=new Font(family,px,(FontStyle)style,GraphicsUnit.Pixel);using var small=new Font(family,px*.8f,(FontStyle)style,GraphicsUnit.Pixel);
  Func<Font,float> up=f=>f.Size*f.FontFamily.GetCellAscent(f.Style)/f.FontFamily.GetEmHeight(f.Style);float down=big.Size*big.FontFamily.GetCellDescent(big.Style)/big.FontFamily.GetEmHeight(big.Style);
  int height=(int)Math.Ceiling(up(big)+down);var ini=new StringBuilder("[symbol_coords]\r\nheight = "+height+"\r\n");var sf=new StringFormat(StringFormat.GenericTypographic);sf.FormatFlags|=StringFormatFlags.MeasureTrailingSpaces|StringFormatFlags.NoClip;
  int x=2,y=2,pad=4;
  for(int i=0;i<256;i++){string s=cp.GetString(new[]{(byte)i});if(i<32||char.IsControl(s[0])){ini.Append(i.ToString("000")+" = 0, 0, 0, 0\r\n");continue;}var f=big;if(s=="\u00a0")s=" ";if(caps&&char.IsLower(s[0])){s=s.ToUpperInvariant();f=small;}
   int w=(int)Math.Round(g.MeasureString(s,f,PointF.Empty,sf).Width+(caps?px*.035f:0));if(x+w+pad*2>=side){x=2;y+=height+pad;}if(y+height>side)throw new Exception("small sheet "+file+" at "+i);
   g.DrawString(s,f,Brushes.White,x+pad/2,y+up(big)-up(f),sf);ini.Append(i.ToString("000")+" = "+(x+pad/2)+", "+y+", "+(x+pad/2+w)+", "+(y+height)+"\r\n");x+=w+pad*2;}
  var p=Pixels(b);for(int i=0;i<p.Length;i+=4)p[i]=p[i+1]=p[i+2]=255;Dds(p,side,side,file+".dds",false);File.WriteAllText(file+".ini",ini.ToString());Console.WriteLine(Path.GetFileName(file)+" height "+height+" to row "+(y+height));}
 static void Trefoil(Graphics g,float c,float R,Brush br){g.FillEllipse(br,c-R*.2f,c-R*.2f,R*.4f,R*.4f);for(int k=0;k<3;k++){using var p=new GraphicsPath();float a=-120+k*120;p.AddArc(c-R,c-R,2*R,2*R,a,60);p.AddArc(c-R*.32f,c-R*.32f,R*.64f,R*.64f,a+60,-60);p.CloseFigure();g.FillPath(br,p);}}
 static Bitmap Sheet(int s,Action<Graphics> f){var b=new Bitmap(s,s,PixelFormat.Format32bppArgb);using var g=Graphics.FromImage(b);g.SmoothingMode=SmoothingMode.AntiAlias;g.PixelOffsetMode=PixelOffsetMode.HighQuality;f(g);return b;}
 public static void Signs(string dir){
  using(var b=Sheet(256,g=>{using var w=new SolidBrush(Color.White);Trefoil(g,128,112,w);}))Save(b,dir+"clair_sign.dds",true);
  // the same with a thin dark edge, to be seen over anything
  using(var b=Sheet(128,g=>{using var d=new SolidBrush(Color.FromArgb(170,0,0,0));for(int k=0;k<16;k++){var t=g.Save();g.TranslateTransform(4*(float)Math.Cos(k*.3927),4*(float)Math.Sin(k*.3927));using var q=new SolidBrush(Color.FromArgb(40,0,0,0));Trefoil(g,64,54,q);g.Restore(t);}using var w=new SolidBrush(Color.FromArgb(255,238,238,238));Trefoil(g,64,54,w);}))Save(b,dir+"clair_pointer_sign.dds",true);
  // a thin blade with a drawn-in foot, the same on both sides of its axis
  using(var b=Sheet(256,g=>{using var p=new GraphicsPath();var o0=new PointF(10,10);Func<float,float,PointF> at=(d,k)=>{double r=(50+k)*Math.PI/180;return new PointF(o0.X+d*(float)Math.Cos(r),o0.Y+d*(float)Math.Sin(r));};
   PointF l1=at(190,24),r1=at(190,-24),foot=at(132,0);p.AddBezier(o0,at(70,19),at(125,21),l1);p.AddBezier(l1,at(158,15),at(140,7),foot);p.AddBezier(foot,at(140,-7),at(158,-15),r1);p.AddBezier(r1,at(125,-21),at(70,-19),o0);p.CloseFigure();
   using var o=new Pen(Color.FromArgb(215,0,0,0),13){LineJoin=LineJoin.Round};g.DrawPath(o,p);using var l=new LinearGradientBrush(new Rectangle(0,0,200,200),Color.White,Color.FromArgb(150,150,150),55f);g.FillPath(l,p);}))Save(b,dir+"clair_pointer.dds",true);
  using(var b=Sheet(8,g=>g.Clear(Color.White)))Save(b,dir+"clair_white.dds",false);
  // a soft shade to put letters on
  {int s=256;var p=new byte[s*8*4];for(int y=0;y<8;y++)for(int x=0;x<s;x++){float t=1-x/(s-1f);p[(y*s+x)*4+3]=(byte)(255*t*t*(3-2*t));}Dds(p,s,8,dir+"clair_shade.dds",false);}
  // light that fades to the right
  {int s=256;var p=new byte[s*8*4];for(int y=0;y<8;y++)for(int x=0;x<s;x++){float t=1-x/(s-1f);int q=(y*s+x)*4;p[q]=p[q+1]=p[q+2]=255;p[q+3]=(byte)(255*t);}Dds(p,s,8,dir+"clair_fade.dds",false);}
  // dark at the top and at the foot of the screen
  {int s=256;var p=new byte[8*s*4];for(int y=0;y<s;y++)for(int x=0;x<8;x++){float t=Math.Abs(y/(s-1f)*2-1);p[(y*8+x)*4+3]=(byte)(255*t*t*t);}Dds(p,8,s,dir+"clair_edge.dds",false);}
  // a thin line that fades to both ends
  {int s=512;var p=new byte[s*4*4];for(int y=0;y<4;y++)for(int x=0;x<s;x++){float t=(float)Math.Sin(Math.PI*x/(s-1));int q=(y*s+x)*4;p[q]=p[q+1]=p[q+2]=255;p[q+3]=(byte)(255*t);}Dds(p,s,4,dir+"clair_line.dds",false);}}
 // Plain pictures for the windows of the menu: clair_<name of the picture of the game>, and the list of them.
 static StringBuilder list,own=new();static Graphics G;static int cx,cy,row;
 static Color T(int v,int a=255)=>Color.FromArgb(a,v,v,v);
 static void Cell(string id,int w,int h,Action<RectangleF> f){if(cx+w+4>1024){cx=2;cy+=row+5;row=0;}var r=new RectangleF(cx,cy,w,h);var s=G.Save();G.SetClip(new RectangleF(cx-2,cy-2,w+4,h+4));f(r);G.Restore(s);list.Append("\t\t<texture id=\"clair_"+id+"\" x=\""+cx+"\" y=\""+cy+"\" width=\""+w+"\" height=\""+h+"\"/>\r\n");cx+=w+5;row=Math.Max(row,h);}
 static void Fill(RectangleF r,Color c){using var b=new SolidBrush(c);r.Inflate(2,2);G.FillRectangle(b,r);}
 static void Bar(float x,float y,float w,float h,Color c){using var b=new SolidBrush(c);G.FillRectangle(b,x,y,w,h);}
 static void Solid(string id,int v,int a=255){Cell(id,8,8,r=>Fill(r,T(v,a)));}
 // A picture that is asked for by its file is a file of its own.
 static void Own(string ui,string id,string name,int v,int a=255){using var b=Sheet(8,g=>g.Clear(T(v,a)));Save(b,ui+name+".dds",false);own.Append("\t<file name=\"ui\\"+name+"\"><texture id=\"clair_"+id+"\" x=\"0\" y=\"0\" width=\"8\" height=\"8\"/></file>\r\n");}
 static void Line(string id,int b,int back,int e,int h,int v,int under,bool arrow=false){int k=0;foreach(int w in new[]{b,Math.Min(back,64),e}){int part=k++;Cell(id+new[]{"_b","_back","_e"}[part],w,h,r=>{Fill(r,T(v));if(under>0)Bar(r.X-1,r.Bottom-1,r.Width+2,2,T(under));if(arrow&&part==2)using(var c=new SolidBrush(T(200)))G.FillPolygon(c,new[]{new PointF(r.X+3,r.Y+h*.4f),new PointF(r.X+w-5,r.Y+h*.4f),new PointF(r.X+w/2f-1,r.Y+h*.68f)});});}}
 static void Frame(string id,int[] w,int[] h,int v,int edge){string[] n={"_lt","_t","_rt","_l","_back","_r","_lb","_b","_rb"};for(int k=0;k<9;k++){int x=k%3,y=k/3;Cell(id+n[k],w[x],h[y],r=>{Fill(r,T(v));var c=T(edge);if(x==0)Bar(r.X-1,r.Y-1,2,r.Height+2,c);if(x==2)Bar(r.Right-1,r.Y-1,2,r.Height+2,c);if(y==0)Bar(r.X-1,r.Y-1,r.Width+2,2,c);if(y==2)Bar(r.X-1,r.Bottom-1,r.Width+2,2,c);});}}
 // The pages of settings: rows that fade to the right, buttons and switches with a little volume.
 static void Shade(RectangleF r,int v0,int a0,int v1,int a1,float angle){var q=r;q.Inflate(3,3);using var b=new LinearGradientBrush(q,T(v0,a0),T(v1,a1),angle);G.FillRectangle(b,q);}
 static void Pill(RectangleF r,Brush b,Pen p){using var o=new GraphicsPath();float d=r.Height;o.AddArc(r.X,r.Y,d,d,90,180);o.AddArc(r.Right-d,r.Y,d,d,270,180);o.CloseFigure();if(b!=null)G.FillPath(b,o);if(p!=null)G.DrawPath(p,o);}
 static void Pages(){
  foreach(var s in new[]{("_e",0),("_h",46),("_t",92),("_d",0)})Cell("opt_row"+s.Item1,320,36,r=>{if(s.Item2>0)Shade(r,255,s.Item2,255,0,0);if(s.Item1=="_t")Bar(r.X-1,r.Y+4,3,r.Height-8,T(255));});
  foreach(var s in new[]{("_e",50,30,78),("_h",88,54,150),("_t",128,86,220),("_d",32,24,44)})Cell("opt_button"+s.Item1,300,60,r=>{Shade(r,s.Item2,255,s.Item3,255,90);using var p=new Pen(T(s.Item4),2);G.DrawRectangle(p,r.X+1,r.Y+1,r.Width-2,r.Height-2);Bar(r.X+2,r.Y+2,r.Width-4,1,T(255,34));});
  foreach(var s in new[]{("_e",34,20,64),("_h",66,44,130),("_t",122,84,235),("_d",24,20,36)})Cell("opt_part"+s.Item1,160,50,r=>{Shade(r,s.Item2,255,s.Item3,255,90);using var p=new Pen(T(s.Item4),2);G.DrawRectangle(p,r.X+1,r.Y+1,r.Width-2,r.Height-2);});
  foreach(var s in new[]{("_e",false,40,96,150),("_h",false,60,170,230),("_t",true,205,255,24),("_d",false,28,48,60)})Cell("opt_switch"+s.Item1,132,68,r=>{var q=r;q.Inflate(-6,-6);using var b=new LinearGradientBrush(r,T(s.Item3*(s.Item2?1:0)+(s.Item2?0:16)),T(s.Item3),90f);using var p=new Pen(T(s.Item4),3);Pill(q,b,p);float d=q.Height-16;using var k=new SolidBrush(T(s.Item5));G.FillEllipse(k,s.Item2?q.Right-d-8:q.X+8,q.Y+8,d,d);});
 }
 public static void Plain(string ui,string descr){using var b=new Bitmap(1024,1024,PixelFormat.Format32bppArgb);using var g=Graphics.FromImage(b);G=g;g.SmoothingMode=SmoothingMode.AntiAlias;list=new StringBuilder("<!-- Made by tools/ui-assets.ps1 -->\r\n<w>\r\n\t<file name=\"ui\\clair_plain\">\r\n");cx=cy=2;row=0;
  Own(ui,"ui\\ui_background_new","clair_dark",9);Solid("ui_options_background",19);Solid("ui_inGame2_opt_main_window",19);Solid("ui_inGame2_picture_window",28);Solid("mcm_tab_background",27);Own(ui,"ui\\ui_console","clair_bright",255);Own(ui,"ui\\ui_noise","clair_none",0,0);
Solid("banner",0,0);
  foreach(var n in new[]{"ui_button_ordinary","ui_button_inv"})foreach(var s in new[]{("_e",40),("_h",72),("_t",104),("_d",27)})Solid(n+s.Item1,s.Item2);
  foreach(var s in new[]{("_e",120,0),("_h",210,0),("_t",220,235),("_d",60,0)}){
   Cell("ui_inGame2_checkbox"+s.Item1,88,58,r=>{using var p=new Pen(T(s.Item2),3);G.DrawRectangle(p,r.X+27,r.Y+13,34,32);if(s.Item3>0)Bar(r.X+34,r.Y+20,20,18,T(s.Item3));});
   Cell("ui_radio"+s.Item1,94,56,r=>{using var p=new Pen(T(s.Item2),3);G.DrawEllipse(p,r.X+30,r.Y+11,34,34);if(s.Item3>0){using var c=new SolidBrush(T(s.Item3));G.FillEllipse(c,r.X+38,r.Y+19,18,18);}});}
  foreach(var n in new[]{"ui_checkbox_TabLED","mcm_checkbox_TabLED"})foreach(var s in new[]{("_e",0),("_h",40),("_t",62),("_d",0)})Cell(n+s.Item1,187,44,r=>{if(s.Item2>0)Fill(r,T(s.Item2));if(s.Item2==62)Bar(r.X-1,r.Y-1,5,r.Height+2,T(235));});
  Line("ui_inGame2_edit_box_1",3,275,3,25,34,96);Line("ui_inGame2_edit_box_2",3,237,3,29,34,96);
  Line("ui_inGame2_servers_list_button",1,129,3,15,38,0);Line("ui_inGame2_empty_frameline_15",1,1,1,15,38,0);
  Line("ui_inGame2_combobox_linetext",3,72,17,20,34,96,true);Line("ui_inGame2_combobox_line",4,24,4,18,74,0);Line("ui_listline",4,28,4,18,62,0);Line("ui_listline2",4,28,4,16,62,0);
  foreach(var s in new[]{("_b",1),("_back",64),("_e",1)})Cell("ui_inGame2_opt_slider_bar"+s.Item1,s.Item2,16,r=>Bar(r.X-1,r.Y+7,r.Width+2,2,T(92)));
  foreach(var s in new[]{("_e",210),("_h",255),("_t",255),("_d",80)})Cell("ui_inGame2_opt_slider_box"+s.Item1,21,16,r=>Bar(r.X+7,r.Y,7,16,T(s.Item2)));
  Frame("ui_icons_PDA_tooltips",new[]{32,32,32},new[]{32,32,32},24,70);Frame("ui_icons_PDA_dialog_frame",new[]{4,4,4},new[]{4,4,4},24,70);Frame("ui_stroketextbox",new[]{10,10,10},new[]{10,10,10},28,70);
  Frame("ui_inGame2_servers_list_frame",new[]{1,64,2},new[]{1,64,2},23,60);Frame("ui_inGame2_combobox",new[]{3,64,2},new[]{3,13,3},28,80);
  Pages();
  Cell("ui_inGame2_message_box",677,267,r=>{Fill(r,T(22));using var p=new Pen(T(78),2);G.DrawRectangle(p,r.X,r.Y,r.Width-1,r.Height-1);});
  g.Flush();Save(b,ui+"clair_plain.dds",false);File.WriteAllText(descr+"clair_plain.xml",list+"\t</file>\r\n"+own+"</w>\r\n");Console.WriteLine("plain to row "+(cy+row));}
}
'@
$ui="$Out\textures\ui\"; $root=Split-Path $PSScriptRoot
New-Item -ItemType Directory -Force $ui | Out-Null
# Heights for a screen of 768 lines, then for the four screens the engine tells apart.
$fonts=@(@('title','Sitka Banner',58,$true),@('menu','Sitka Banner',30,$true),@('head','Sitka Banner',22,$true),@('text','Segoe UI',16.5,$false),@('bold','Segoe UI Semibold',16.5,$false),@('small','Segoe UI',13.5,$false))
$ltx="; Made by tools/ui-assets.ps1`r`n"
foreach($f in $fonts){
 $ltx+="[ui_font_clair_$($f[0])]`r`nshader = hud\font`r`n"
 foreach($s in @(@('texture',768),@('texture1600',1080),@('texture2160',1440),@('texture_4k',2160))){
  $px=$f[2]*$s[1]/768; $side=512; while($side*$side*.72 -lt $px*$px*1.33*.62*225){$side*=2}
  for(;;$side*=2){ try{ [Ui]::Font($f[1],0,$px,$f[3],$side,"${ui}clair_$($f[0])_$($s[1])"); break }catch{ if($side -ge 4096 -or "$_" -notmatch 'small sheet'){throw} } }
  $ltx+="$($s[0]) = ui\clair_$($f[0])_$($s[1])`r`n"
 }
}
[IO.File]::WriteAllText("$Out\configs\mod_system_zzzzzzzzzz_clair_fonts.ltx",$ltx)
[Ui]::Signs($ui)
New-Item -ItemType Directory -Force "$Out\configs\ui\textures_descr" | Out-Null
[Ui]::Plain($ui,"$Out\configs\ui\textures_descr\")
