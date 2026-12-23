#include "mesh.h"
#include <QtTest>
#include <archive.h>
#include <archive_entry.h>

class TestMesh : public QObject {
    Q_OBJECT
private slots:
    void isolatedReader() {
        QTemporaryDir dir;
        QFile file(dir.filePath("model.stl"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("vertex 0 0 0\nvertex 0 1 0\nvertex 1 0 0\n");
        file.close();
        // The build test also runs this slot alone with a missing or fake worker.
        if (qEnvironmentVariableIsSet("FOLIO_TEST_INVALID_READER")) {
            QVERIFY(readMesh(file.fileName()).empty());
            return;
        }
        QCOMPARE(readMesh(file.fileName()).size(), 1u);
        QString link = dir.filePath("link.stl");
        QVERIFY(file.link(link));
        QVERIFY(readMesh(link).empty());
    }

    void invalidInput() {
        QTemporaryDir dir;
        QFile file(dir.filePath("invalid.STL"));
        for (auto line : {"vertexBAD 1 0 0", "vertex nan 0 0", "vertex 0 0 0"}) {
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(line);
            file.write("\nvertex 0 0 0\nvertex 0 0 0\n");
            file.close();
            QVERIFY(readMesh(file.fileName()).empty());
        }
        QVERIFY(file.resize(64 * 1024 * 1024 + 1));
        QVERIFY(readMesh(file.fileName()).empty());
    }

    void formats() {
        QTemporaryDir dir;
        QFile file(dir.filePath("final.stl"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("solid test\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 1 0 0\nvertex 0 2 0\nendloop\nendfacet\nendsolid\n");
        file.close();
        auto mesh=readMesh(file.fileName());
        QCOMPARE(mesh.size(),1u);
        auto image=renderMesh(mesh,0,0,1);
        QVERIFY(qAlpha(image.pixel(150,200)));
        QVERIFY(image!=renderMesh(mesh,60,30,1));
        QVERIFY(image!=renderMesh(mesh,0,0,2));

        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(80,0));
        QDataStream out(&file);
        out.setByteOrder(QDataStream::LittleEndian);
        out.setFloatingPointPrecision(QDataStream::SinglePrecision);
        out << quint32(1) << QVector3D(0,0,1) << QVector3D() << QVector3D(1,0,0) << QVector3D(0,2,0) << quint16(0);
        file.close();
        QVERIFY(readMesh(file.fileName())==mesh);
        QVERIFY(file.resize(95));
        QVERIFY(readMesh(file.fileName()).empty());

        QString path=dir.filePath("finalfinal.3mf");
        QByteArray xml=R"(<model><resources><object id="1"><mesh><vertices>
            <vertex x="0" y="0" z="0"/><vertex x="1" y="0" z="0"/><vertex x="0" y="2" z="0"/>
            </vertices><triangles><triangle v1="0" v2="1" v3="2"/></triangles></mesh>
            </object></resources><build><item objectid="1"/></build></model>)";
        xml.insert(7,QByteArray(40000,' '));
        for (bool valid : {true,false}) {
            if (!valid) xml.replace("v3=\"2\"","v3=\"9\"");
            auto zip=archive_write_new();
            archive_write_set_format_zip(zip);
            QCOMPARE(archive_write_open_filename(zip,qPrintable(path)),ARCHIVE_OK);
            auto entry=archive_entry_new();
            archive_entry_set_pathname(entry,"3D/3dmodel.model");
            archive_entry_set_filetype(entry,AE_IFREG);
            archive_entry_set_size(entry,xml.size());
            QCOMPARE(archive_write_header(zip,entry),ARCHIVE_OK);
            QCOMPARE(archive_write_data(zip,xml.data(),xml.size()),xml.size());
            archive_entry_free(entry);
            archive_write_free(zip);
            if (valid) QVERIFY(readMesh(path)==mesh);
            else QVERIFY(readMesh(path).empty());
        }
    }
};
QTEST_MAIN(TestMesh)
#include "test_mesh.moc"
