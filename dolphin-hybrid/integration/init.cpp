#include "database.h"
#include "global.h"
#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if (argc!=2 || QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) != QString::fromLocal8Bit(argv[1])
        || !QFileInfo("/hybrid/index-sample.sh").exists()) return 2;
    return Baloo::globalDatabaseInstance()->open(Baloo::Database::CreateDatabase) == Baloo::Database::OpenResult::Success ? 0 : 1;
}
