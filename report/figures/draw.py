"""Redraw vector figures with Python 3 and ReportLab, using the adjacent CSV."""
import csv
import math
from pathlib import Path
from statistics import median
from reportlab.pdfgen.canvas import Canvas
from reportlab.lib.colors import HexColor

ROOT = Path(__file__).resolve().parent
W = 520
INK, MUTED, GRID = "#172c37", "#475a66", "#cbd5da"
BLUE, TEAL, AMBER = "#236697", "#08796e", "#a45420"
PALE = ["#ffffff", "#e8e8e8", "#f6f6f6"]

def pen(c, col, width=0.8):
    c.setStrokeColor(HexColor(col))
    c.setLineWidth(width)

def label(c, x, y, s, size=8, bold=False, col=INK, align="left"):
    c.setFillColor(HexColor(col))
    c.setFont("Helvetica-Bold" if bold else "Helvetica", size)
    getattr(c, {"left":"drawString","mid":"drawCentredString","right":"drawRightString"}[align])(x,y,s)

def figure_text(c, x, y, s, size=8.8, bold=False, align="left"):
    c.setFillColor(HexColor("#222222"))
    c.setFont("Times-Bold" if bold else "Times-Roman", size)
    (c.drawCentredString if align == "mid" else c.drawString)(x, y, s)

def cell(c,x,y,w,h,s,fill,fs=8):
    c.setFillColor(HexColor(fill))
    pen(c,"#555555",0.55)
    c.rect(x,y,w,h,fill=1)
    figure_text(c,x+w/2,y+h/2-fs/3,s,fs,align="mid")

def arrow(c,x,y,z):
    pen(c,"#494949",0.6)
    c.line(x,y,z,y)
    c.line(z-4,y+2,z,y)
    c.line(z-4,y-2,z,y)

def design(c):
    figure_text(c,0,160,"(a)  Reorder the send window",10,True)
    figure_text(c,0,144,"Example: three nodes A–C, two ranks per node.",8)
    figure_text(c,0,124,"V1   Source-rank order",8,True)
    figure_text(c,0,85,"V2–V4   Destination-node order",8,True)
    for i in range(6):
        for y,d,s in [(102,i%3,i//3),(63,i//2,i%2)]:
            cell(c, i*32,y,32,17,chr(65+d)+str(s),PALE[d])
    figure_text(c,0,44,"B0 and B1 contain the two local senders’ rows",8)
    figure_text(c,0,32,"for node B. Adjacent rows form one MPI send.",8)
    pen(c,"#b0b0b0",0.45); c.line(210,26,210,164)
    figure_text(c,223,160,"(b)  Schedule six remote blocks on seven nodes",10,True)
    figure_text(c,223,144,"Each column is a batch; numbers identify peer steps.",8)
    for y,w,title in [(110,1,"V3"),(81,2,"Width 2"),(52,6,"V4, 64 B")]:
        figure_text(c,223,y+4,title,8,True)
        for i in range(0,6,w):
            x=275+i*39
            cell(c,x,y,39*w-4,17," + ".join(str(j+1) for j in range(i,i+w)),PALE[0],8)
    figure_text(c,223,31,"Post peers",8); arrow(c,267,34,282)
    figure_text(c,286,31,"wait",8); arrow(c,307,34,323)
    figure_text(c,327,31,"publish",8); arrow(c,359,34,375)
    figure_text(c,379,31,"unpack before slot reuse",8)

def plot(c):
    rows=list(csv.DictReader((ROOT/"latency.csv").open()))
    cols=[("v3",BLUE,"V3 pipeline",[]),("width2",AMBER,"Fixed width 2",[3,2]),
          ("mpi","#534d67","Native MPI",[1,2]),("v4",TEAL,"Standalone V4",[])]
    for i,(_,col,name,dash) in enumerate(cols):
        x=53+i*105
        pen(c,col,1.6);c.setDash(dash);c.line(x,171,x+17,171);c.setDash([])
        label(c,x+21,168,name,8)
    for i,n in enumerate((4,5,7)):
        left=26+174*i; bottom=28; pw=135; ph=113
        fx=lambda m:left+math.log2(m/16)*pw/7
        fy=lambda v:bottom+math.log2(v/8)*ph/7.2
        label(c,left,bottom+ph+7,f"({chr(97+i)})  {n} nodes · {n*10} ranks",9,True)
        for t in [8,32,128,512]:
            y=fy(t);pen(c,GRID,.45);c.line(left,y,left+pw,y)
            label(c,left-4,y-2,str(t),7,align="right")
        for m in [16,64,256,1024,2048]:
            label(c,fx(m),bottom-11,"1k" if m==1024 else "2k" if m==2048 else str(m),7,align="mid")
        for v,col,_,dash in cols:
            rr=sorted([r for r in rows if int(r["nodes"])==n and r["variant"]==v],key=lambda r:int(r["bytes"]))
            pts=[(fx(int(r["bytes"])),fy(float(r["median"]))) for r in rr]
            for r,(x,y) in zip(rr,pts):
                pen(c,col,.48); c.line(x,fy(float(r["min"])),x,fy(float(r["max"])))
            pen(c,col,1.35);c.setDash(dash)
            for a,b in zip(pts,pts[1:]): c.line(*a,*b)
            c.setDash([])
            for x,y in pts:
                c.setFillColor(HexColor(col));c.circle(x,y,1.25,fill=1,stroke=0)
    label(c,260,1,"Bytes per destination rank (log scale)   ·   vertical axis: slowest-rank latency (µs, log scale)",8,align="mid")

if __name__=="__main__":
    for name,h,draw in [("design",174,design),("latency",185,plot)]:
        c=Canvas(str(ROOT/(name+".pdf")),pagesize=(W,h))
        draw(c);c.showPage();c.save()
