#include "mesh.h"
#include <archive.h>
#include <archive_entry.h>
#include <QtConcurrentRun>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QXmlStreamReader>
#include <QtEndian>
#include <cmath>
#include <limits>

namespace {
constexpr int maxTriangles = 500000;
constexpr int maxFileBytes = 64 * 1024 * 1024;
constexpr int maxXmlBytes = 96 * 1024 * 1024;
constexpr int stlHeaderBytes = 84; // 80-byte header and little-endian triangle count
constexpr int stlFaceBytes = 50;   // normal, three vertices and two attribute bytes
using V = QVector3D;
struct Invalid {};
void check(bool valid) { if (!valid) throw Invalid{}; }

Mesh stl(QFile &file) {
    auto data = file.read(maxFileBytes);
    Mesh result;
    const auto count = data.size() < stlHeaderBytes ? 0u
        : qFromLittleEndian<quint32>(data.constData() + 80);
    if (stlHeaderBytes + qint64(count) * stlFaceBytes == data.size()) {
        check(count <= maxTriangles);
        result.reserve(count);
        for (int i = stlHeaderBytes; i < data.size(); i += stlFaceBytes) {
            Face face;
            for (int j=0; j<9; ++j)
                face[j/3][j%3] = qFromLittleEndian<float>(data.constData()+i+12+4*j);
            result.push_back(face);
        }
    } else {
        Face face;
        int n=0;
        for (qsizetype start=0, end; start<data.size(); start=end+1) {
            end=data.indexOf('\n',start);
            if (end<0) end=data.size();
            auto line=QByteArrayView(data).sliced(start,end-start);
            line = line.trimmed();
            if (!line.startsWith("vertex")) continue;
            check(line.size() <= 1024);
            auto parts = line.toByteArray().simplified().split(' ');
            check(parts.size()==4 && parts.first()=="vertex" && result.size()<maxTriangles);
            for (int i=0; i<3; ++i) {
                bool ok;
                face[n][i]=parts[i+1].toFloat(&ok);
                check(ok);
            }
            if (++n==3) { result.push_back(face); n=0; }
        }
        check(!n);
    }
    return result;
}

Mesh model(archive *zip, int &remaining) {
    using namespace Qt::Literals::StringLiterals;
    QXmlStreamReader xml;
    static constexpr QLatin1StringView coordinates[] = {"x"_L1, "y"_L1, "z"_L1};
    static constexpr QLatin1StringView indices[] = {"v1"_L1, "v2"_L1, "v3"_L1};
    std::vector<V> vertices;
    Mesh result;
    char buf[32768];

    for (;;) {
        auto count=archive_read_data(zip,buf,sizeof buf);
        check(count >= 0 && count <= remaining);
        remaining -= count;
        if (!count) break;
        xml.addData(QByteArray(buf,count));
        while (!xml.atEnd()) {
            xml.readNext();
            check(!xml.isDTD());
            if (!xml.isStartElement()) continue;
            auto name=xml.name();
            const auto attributes = xml.attributes();
            if (name==u"mesh") vertices.clear();
            if (name==u"vertex") {
                V v;
                check(vertices.size()<maxTriangles*3);
                for (int i=0; i<3; ++i) {
                    bool ok;
                    v[i]=attributes.value(coordinates[i]).toFloat(&ok);
                    check(ok);
                }
                vertices.push_back(v);
            }
            if (name==u"triangle") {
                Face face;
                check(result.size()<maxTriangles);
                for (int i=0; i<3; ++i) {
                    bool ok;
                    uint index=attributes.value(indices[i]).toUInt(&ok);
                    check(ok && index<vertices.size());
                    face[i]=vertices[index];
                }
                result.push_back(face);
            }
        }
        check(!xml.hasError() || xml.error()==QXmlStreamReader::PrematureEndOfDocumentError);
    }
    check(!xml.hasError());
    return result;
}
Mesh threeMf(QFile &file) {
    std::unique_ptr<archive,decltype(&archive_read_free)> zip(archive_read_new(),archive_read_free);
    archive_read_support_format_zip(zip.get());
    check(archive_read_open_fd(zip.get(),file.handle(),32768)==ARCHIVE_OK);
    int remaining = maxXmlBytes;
    archive_entry *entry;
    for (int i=0; i<2048 && archive_read_next_header(zip.get(),&entry)==ARCHIVE_OK; ++i) {
        auto name=QString::fromUtf8(archive_entry_pathname(entry)).toLower();
        if (name.startsWith("3d/") && name.endsWith(".model")) {
            auto result=model(zip.get(), remaining);
            if (!result.empty()) return result;
        }
    }
    return {};
}
}

Mesh readMesh(const QString &path) {
    try {
        QFile file(path);
        check(QFileInfo(path).isFile() && file.open(QIODevice::ReadOnly) && file.size()<=maxFileBytes);
        Mesh result=path.endsWith(".stl",Qt::CaseInsensitive) ? stl(file) : threeMf(file);
        check(!result.empty());
        V lo=result.front()[0], hi=lo;
        for (auto &face: result) for (auto v: face) for (int i=0;i<3;++i) {
            check(std::abs(v[i])<1e10f);
            lo[i]=std::min(lo[i],v[i]);
            hi[i]=std::max(hi[i],v[i]);
        }
        float size=(hi-lo).length();
        check(size>1e-10f);
        for (auto &face:result) for (auto &v:face) v=(v-(lo+hi)*0.5f)/size;
        return result;
    } catch (Invalid &) { return {}; }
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
