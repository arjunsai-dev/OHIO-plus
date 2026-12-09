NR>1 {lat[$2,$4,$3]=$6+0}
function median(x,n,    i,j,t){
 for(i=2;i<=n;i++){t=x[i];j=i;while(j>1 && x[j-1]>t){x[j]=x[j-1];j--}x[j]=t}
 return (x[int((n+1)/2)]+x[int((n+2)/2)])/2
}
END{
 nv=split(variants,vs," ");nb=split("16 32 64 128 256 384 512 640 768 896 1024 2048",bs," ")
 print "Slowest-rank latency per call (us); speedup = comparator / standalone V4, paired by launch round."
 printf "%-14s %6s %3s %10s %10s %10s %6s %12s\n","Variant","B/peer","N","Median","Min","Max","Pairs","V4 speedup"
 for(b=1;b<=nb;b++)for(v=1;v<=nv;v++){
   n=p=0
   for(i=0;i<5;i++){
     k=vs[v] SUBSEP bs[b] SUBSEP i;ref="v4" SUBSEP bs[b] SUBSEP i
     if(k in lat){x[++n]=lat[k];if(ref in lat)y[++p]=lat[k]/lat[ref]}
   }
   if(n){m=median(x,n);gain=p?sprintf("%.3fx",median(y,p)):"-"
   printf "%-14s %6d %3d %10.3f %10.3f %10.3f %6d %12s\n",vs[v],bs[b],n,m,x[1],x[n],p,gain}
   if(n!=5)partial=1
 }
 print partial?"PARTIAL":"COMPLETE"
}
