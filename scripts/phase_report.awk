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
    split(file,f,"-")
    variant=f[1]; mode=f[2]; bytes=f[3]+0
}
/^(mpi|v3),/ && mode=="latency" {
    split($0,row,",")
    add(variant SUBSEP bytes,row[13])
}
/^# phase_us / && mode=="profile" {
    split($4,r,"=")
    role=(r[2]%10==0 ? "leader" : "peer")
    for(i=1;i<=5;i++) add(variant SUBSEP bytes SUBSEP role SUBSEP i,$(9+i))
}
END {
    kinds[1]="mpi"; kinds[2]="v3"; kinds[3]="pipeline"
    kmax=(nodes==4 ? 3 : 2)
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
    print "\nProfile (us/call): median across ranks of each role and all 5 launches."
    print "Wait is exposed MPI_Waitall time. Peer synchronization can overlap leader wait."
    printf "%7s %-9s %-7s %9s %9s %9s %9s %9s\n","B/peer","Schedule","Role","Pack","Sync","Post","Wait","Unpack"
    for(b=16;b<=1024;b*=2) for(k=2;k<=kmax;k++) for(j=0;j<2;j++){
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
