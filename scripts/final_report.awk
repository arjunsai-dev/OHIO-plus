{ key=$1 SUBSEP $3 SUBSEP $2
  x=$5+0;i=++count[key];while(i>1 && val[key,i-1]>x){val[key,i]=val[key,i-1];i--}val[key,i]=x
  path[key]=$6; sizes[$1,$3]=1 }
END {
 split("6 5 7 32",nodes);split("mpi v3 width2 v4 v4-native",alg)
 print "Slowest-rank latency in us/call; 32 nodes are logical"
 printf "%5s %7s %-12s %-8s %3s %10s %10s %10s %8s\n","Nodes","B/peer","Algorithm","Selected","N","Median","Min","Max","vsV3"
 for(j=1;j<=4;j++){n=nodes[j];for(b=1;b<=2049;b++)if(sizes[n,b]){
 for(a=1;a<=5;a++){key=n SUBSEP b SUBSEP alg[a];k=count[key];if(!k)continue
 m=(val[key,int((k+1)/2)]+val[key,int((k+2)/2)])/2
 base=n SUBSEP b SUBSEP "v3";s=count[base]
 gain=(s && m)?sprintf("%.2fx",(val[base,int((s+1)/2)]+val[base,int((s+2)/2)])/(2*m)):"-"
 printf "%5d %7d %-12s %-8s %3d %10.3f %10.3f %10.3f %8s\n",n,b,alg[a],path[key],k,m,val[key,1],val[key,k],gain
 }}}
}
