#pragma once
#include <array>
#include <memory>
#include <vector>
#include <QImage>
#include <QMatrix4x4>
#include <QQuickPaintedItem>
#include <QFutureWatcher>
#include <QVector3D>
#include <QTimer>

using Face = std::array<QVector3D,3>;
using Mesh = std::vector<Face>;
Mesh readMesh(const QString &path);
QImage renderMesh(const Mesh &mesh, float yaw, float pitch, float zoom);

class MeshView : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
public:
    MeshView();
    QString source() const { return path; }
    void setSource(QString value);
    void paint(QPainter *) override;
    Q_INVOKABLE void rotateBy(float x, float y);
    Q_INVOKABLE void scaleBy(float factor);
    Q_INVOKABLE void resetView();
signals:
    void sourceChanged();
private:
    void refresh();
    QString path, loading;
    QTimer delay;
    QFutureWatcher<Mesh> reader;
    QFutureWatcher<QImage> renderer;
    std::shared_ptr<const Mesh> mesh;
    QImage frame;
    float yaw = -35, pitch = -60, zoom = 1;
    bool dirty = false, failed = false;
    int generation = 0, rendering = -1;
};
