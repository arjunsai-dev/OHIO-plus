{ key=$1 SUBSEP $2; data[key,++count[key]]=$3 }
END {
    total=split(variants, names," ")
    print "Median slowest-rank latency (us/call) | columns are bytes per destination"
    printf "%-18s","Variant"
    for(b=16;b<=1024;b*=2) printf "%12d",b
    print "    Samples"
    for(i=1;i<=total;i++){
        v=names[i]; printf "%-18s",v; samples=0
        for(b=16;b<=1024;b*=2){
            key=v SUBSEP b;n=count[key];samples+=n
            for(j=2;j<=n;j++){
                x=data[key,j];k=j
                while(k>1 && data[key,k-1]+0>x+0){data[key,k]=data[key,k-1];k--}
                data[key,k]=x
            }
            if(n)printf "%12.3f",(data[key,int((n+1)/2)]+data[key,int((n+2)/2)])/2
            else printf "%12s","-"
        }
        printf "    %d/%d\n",samples,7*repeats
        if(samples!=7*repeats)partial=1
    }
    print partial?"PARTIAL":"COMPLETE"
}
