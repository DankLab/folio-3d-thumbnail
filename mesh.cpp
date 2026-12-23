#include "mesh.h"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFile>
#include <QPainter>
#include <QProcess>
#include <QtConcurrentRun>
#include <cmath>
#include <cstring>
#include <limits>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using V = QVector3D;

Mesh readMesh(const QString &path) {
    const bool stl = path.endsWith(".stl", Qt::CaseInsensitive);
    if (!stl && !path.endsWith(".3mf", Qt::CaseInsensitive)) return {};

    // Open once. Pass this exact descriptor, never a path that can be swapped.
    QFile input;
    int fd = ::open(QFile::encodeName(path), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return {};
    if (!input.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    struct stat info;
    if (fd < 3 || fstat(fd, &info) || !S_ISREG(info.st_mode)
        || info.st_size <= 0 || info.st_size > maxFileBytes) return {};

    QProcess reader;
    reader.setProcessEnvironment(QProcessEnvironment{});
    reader.setWorkingDirectory("/");
    reader.setStandardErrorFile(QProcess::nullDevice());
    reader.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors
                                    | QProcess::UnixProcessFlag::DisableCoreDumps);
    reader.setChildProcessModifier([fd] {
        if (dup2(fd, STDIN_FILENO) < 0) _exit(1);
    });
    QDeadlineTimer deadline(10000);
    reader.start(QCoreApplication::applicationDirPath() + "/folio-3d-reader",
                 {stl ? "stl" : "3mf"}, QIODevice::ReadOnly);
    if (!reader.waitForStarted(2000)) return {};

    // Treat all worker output as untrusted. Never allocate based on a supplied count.
    QByteArray bytes;
    while (reader.state() != QProcess::NotRunning) {
        if (deadline.hasExpired()) {
            reader.kill();
            reader.waitForFinished();
            return {};
        }
        reader.waitForReadyRead(int(deadline.remainingTime()));
        bytes += reader.readAllStandardOutput();
        if (bytes.size() > qsizetype(maxTriangles * sizeof(Face))) {
            reader.kill();
            reader.waitForFinished();
            return {};
        }
    }
    if (reader.exitStatus() != QProcess::NormalExit || reader.exitCode() != 0
        || bytes.isEmpty() || bytes.size() % sizeof(Face)) return {};
    Mesh result(bytes.size() / sizeof(Face));
    std::memcpy(result.data(), bytes.constData(), bytes.size());
    for (const auto &face : result)
        for (const auto &vertex : face)
            for (int i = 0; i < 3; ++i)
                if (!(std::abs(vertex[i]) <= 1.f)) return {};
    return result;
}

// Orthographic projection with a fixed-size depth buffer. No idle redraws.
QImage renderMesh(const Mesh &mesh, float yaw, float pitch, float zoom) {
    constexpr int side=384;
    QImage image(side,side,QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    std::vector<float> depth(side*side, -std::numeric_limits<float>::infinity());
    QMatrix4x4 view;
    view.translate(side/2,side/2);
    view.scale(side*zoom*.94f,-side*zoom*.94f,side*zoom*.94f);
    view.rotate(pitch,1,0,0);
    view.rotate(yaw,0,0,1);
    qint64 budget=40000000;
    for (auto &face:mesh) {
        V a=view.map(face[0]), b=view.map(face[1]), c=view.map(face[2]);
        V u=b-a, v=c-a, normal=V::crossProduct(u,v);
        if (std::abs(normal.z())<0.0001f) continue;
        int left=std::max(0,int(std::min({a.x(),b.x(),c.x()})));
        int right=std::min(side-1,int(std::max({a.x(),b.x(),c.x()})));
        int top=std::max(0,int(std::min({a.y(),b.y(),c.y()})));
        int bottom=std::min(side-1,int(std::max({a.y(),b.y(),c.y()})));
        if (left>right || top>bottom) continue;
        budget-=(right-left+1)*(bottom-top+1);
        if (budget<0) return {};
        auto n=normal.normalized()*(normal.z()>0?1:-1);
        float light=.48f+.5f*V::dotProduct(n,V(-.35f,-.6f,.7f));
        auto color=qRgb(int(154*light),int(213*light),int(250*light));
        for (int y=top;y<=bottom;++y) {
            auto row=reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x=left;x<=right;++x) {
                float dx=x+.5f-a.x(),dy=y+.5f-a.y();
                float s=(dx*v.y()-dy*v.x())/normal.z();
                float t=(dy*u.x()-dx*u.y())/normal.z();
                if (s<0 || t<0 || s+t>1) continue;
                float z=a.z()+s*u.z()+t*v.z();
                auto &d=depth[y*side+x];
                if (z>d) { d=z; row[x]=color; }
            }
        }
    }
    return image;
}

MeshView::MeshView() {
    delay.setSingleShot(true);

    connect(&delay,&QTimer::timeout,this,[this] {
        if (path.isEmpty() || !loading.isEmpty()) return;
        loading=path;
        reader.setFuture(QtConcurrent::run(readMesh,path));
    });
    connect(&reader,&QFutureWatcher<Mesh>::finished,this,[this] {
        const bool current = loading == path;
        loading.clear();
        if (!current) {
            // The debounce may already have expired while the last file loaded.
            if (!path.isEmpty() && !delay.isActive()) delay.start(0);
            return;
        }
        delay.stop();
        mesh=std::make_shared<Mesh>(reader.future().takeResult());
        failed=mesh->empty();
        refresh();
        update();
    });
    connect(&renderer,&QFutureWatcher<QImage>::finished,this,[this] {
        if (rendering==generation) {
            frame=renderer.result();
            failed=frame.isNull();
            update();
        }
        rendering=-1;
        if (dirty) refresh();
    });
}
void MeshView::setSource(QString value) {
    if (path==value) return;
    path=value;
    ++generation;
    frame={};
    mesh.reset();
    failed=dirty=false;
    if (path.isEmpty()) delay.stop();
    else delay.start(140);
    update();
    emit sourceChanged();
}
void MeshView::refresh() {
    if (!mesh || mesh->empty()) return;
    dirty=rendering!=-1;
    if (dirty) return;
    rendering=generation;
    renderer.setFuture(QtConcurrent::run([m=mesh,y=yaw,p=pitch,z=zoom]{return renderMesh(*m,y,p,z);}));
}
void MeshView::rotateBy(float x,float y) { yaw+=x*.7f; pitch+=y*.7f; refresh(); }
void MeshView::scaleBy(float factor) { zoom=qBound(.4f,zoom*factor,5.f); refresh(); }
void MeshView::resetView() { yaw=-35; pitch=-60; zoom=1; refresh(); }
void MeshView::paint(QPainter *p) {
    if (frame.isNull()) {
        p->setPen(QColor("#929ca8"));
        p->drawText(boundingRect(),Qt::AlignCenter,failed ? tr("No 3D preview") : QStringLiteral("…"));
        return;
    }
    qreal d=qMin(width(),height());
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->drawImage(QRectF((width()-d)/2,(height()-d)/2,d,d),frame);
}
