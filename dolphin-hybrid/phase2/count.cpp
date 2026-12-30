#include "kdirectorycontentscounterworker.h"
#include <QCoreApplication>
#include <cstdio>
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    using W=KDirectoryContentsCounterWorker;
    W w;
    QObject::connect(&w,&W::result,[](QString,int n,long long size){printf("%d %lld\n",n,size);});
    for(int hidden=0;hidden<2;hidden++)
        for(int depth : {0,1,2,10})
            w.countDirectoryContents(QString::fromLocal8Bit(argv[1]),hidden?W::CountHiddenFiles:W::NoOptions,depth);
    w.stop();
    w.countDirectoryContents(QString::fromLocal8Bit(argv[1]),W::NoOptions,10);
}
