#include <bb/cascades/Application>
#include <bb/cascades/QmlDocument>
#include <bb/cascades/AbstractPane>
#include <stdio.h>
#include <stdarg.h>
#include <QDeclarativeError>
#include <QMetaObject>
#include <QtGlobal>

using namespace bb::cascades;

static void dbg(const char *fmt, ...) {
    FILE *f = fopen("/var/rootdata/app_debug.log", "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void qtHandler(QtMsgType type, const char *msg) {
    (void)type;
    dbg("QT: %s", msg ? msg : "(null)");
}

int main(int argc, char **argv)
{
    qInstallMsgHandler(qtHandler);
    dbg("handler installed");
    dbg("main start");
    Application app(argc, argv);
    QmlDocument *qml = QmlDocument::create("asset:///main.qml").parent(&app);
    dbg("qml=%p hasErrors=%d", (void*)qml, qml ? (int)qml->hasErrors() : -1);
    if (qml && qml->hasErrors()) {
        QList<QDeclarativeError> errs = qml->errors();
        for (int i = 0; i < errs.size(); ++i) dbg("QMLERR: %s", errs.at(i).toString().toUtf8().constData());
    }
    if (qml && !qml->hasErrors()) {
        AbstractPane *root = qml->createRootObject<AbstractPane>();
        dbg("root=%p", (void*)root);
        if (root) {
            app.setScene(root);
        }
    }
    dbg("entering exec");
    int rc = app.exec();
    dbg("exec returned %d", rc);
    return rc;
}
