# Input: all sweep logs from one result directory; pass -v nodes=N.
function median(key,    i,j,x,n) {
    n=count[key]
    for(i=2;i<=n;i++){
        x=value[key,i]
        for(j=i;j>1 && value[key,j-1]>x;j--) value[key,j]=value[key,j-1]
        value[key,j]=x
    }
    return (value[key,int((n+1)/2)]+value[key,int((n+2)/2)])/2
}
function add(key,x){value[key,++count[key]]=x+0}
FNR==1 {
    file=FILENAME
    sub(/^.*\//,"",file)
    nf=split(file,f,"-"); mode=f[nf-2]; bytes=f[nf-1]+0
    variant=file; sub(/-(latency|profile)-[0-9]+-[0-9]+[.]log$/,"",variant)
}
/^(mpi|bruck|pairwise|serial|v1|v2|v3|v4|adaptive),/ && mode=="latency" {
    split($0,row,",")
    add(variant SUBSEP bytes,row[13])
}
/^# paired_selection / && variant=="adaptive" {
    split($4,g,"="); split($6,c,"="); split($7,calfield,"=")
    add("gain" SUBSEP bytes,g[2]); add("cal" SUBSEP bytes,calfield[2]); wins[bytes]+=(c[2]=="v3")
}
/^# phase_us / && mode=="profile" {
    split($4,r,"=")
    role=(r[2]%10==0 ? "leader" : "peer")
    for(i=1;i<=5;i++) add(variant SUBSEP bytes SUBSEP role SUBSEP i,$(9+i))
}
END {
    kmax=split("mpi mpi-bruck mpi-nonblocking mpi-pairwise mpi-plum serial v1 v2 v3 adaptive bruck pairwise v4",kinds," ")
    full=(count["v4" SUBSEP 16]>0 || count["adaptive" SUBSEP 16]>0)
    if(!full) kmax=split("mpi v3",kinds," ")
    if(nodes==4) kinds[++kmax]="pipeline"
    printf "\nAll-to-all comparison | %d nodes x 10 ranks | %d ranks\n",nodes,nodes*10
    print "Latency in us/call: median of 5 launches, slowest rank, 500 calls after 100 warmups."
    printf "%7s","B/peer"
    for(k=1;k<=kmax;k++) printf " %12s",kinds[k]
    print "   Fastest    MPI/fastest"
    for(b=16;b<=1024;b*=2){
        printf "%7d",b
        for(k=1;k<=kmax;k++){
            key=kinds[k] SUBSEP b
            if(count[key]!=5){print "  INCOMPLETE"; exit 1}
            t=median(key)
            if(k==1){base=t; best=t; winner=kinds[k]}
            if(t<best){best=t; winner=kinds[k]}
            printf " %12.3f",t
        }
        printf "   %-9s %8.2fx\n",winner,base/best
    }
    if(full) {
    print "\nV3 and V4 comparison (speedup above 1 favors denominator)"
    print " B/peer     MPI/V3   Bruck/V3  IntelBruck/V3     V3/V4     MPI/V4"
    for(b=16;b<=1024;b*=2){
        t=median("v3" SUBSEP b); u=median("v4" SUBSEP b)
        printf "%7d %10.2f %10.2f %14.2f %9.2f %10.2f\n",b,median("mpi" SUBSEP b)/t,median("bruck" SUBSEP b)/t,median("mpi-bruck" SUBSEP b)/t,t/u,median("mpi" SUBSEP b)/u
    }
    print "\nAdaptive calibration (medians over five launches)"
    print " B/peer   MPI-V3 us   V3 selections/5   Calibration us"
    for(b=16;b<=1024;b*=2) printf "%7d %11.3f %17d %16.2f\n",b,median("gain" SUBSEP b),wins[b],median("cal" SUBSEP b)
    }
    print "\nProfile (us/call): median across ranks of each role and all 5 launches."
    print "Wait is exposed MPI_Waitall time. Peer synchronization can overlap leader wait."
    printf "%7s %-9s %-7s %9s %9s %9s %9s %9s\n","B/peer","Schedule","Role","Pack","Sync","Post","Wait","Unpack"
    for(b=16;b<=1024;b*=2) for(k=2;k<=kmax;k++) for(j=0;j<2;j++){
        if(kinds[k] !~ /^(v3|v4|pipeline)$/) continue
        role=(j ? "peer" : "leader")
        printf "%7d %-9s %-7s",b,kinds[k],role
        for(i=1;i<=5;i++){
            key=kinds[k] SUBSEP b SUBSEP role SUBSEP i
            if(count[key]!=5*nodes*(j ? 9 : 1)){print "  INCOMPLETE"; exit 1}
            printf " %9.3f",median(key)
        }
        print ""
    }
}
