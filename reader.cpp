#include "geometry.h"
#include <archive.h>
#include <archive_entry.h>
#include <QFile>
#include <QXmlStreamReader>
#include <QtEndian>
#include <cmath>
#include <limits>

#include <seccomp.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <cstring>

namespace {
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


Mesh parse(QFile &file, bool isStl) {
    try {
        Mesh result = isStl ? stl(file) : threeMf(file);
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

static bool limitResource(int resource, rlim_t value) {
    const rlimit limit{value, value};
    return setrlimit(resource, &limit) == 0;
}

// No filesystem lookups, network, process creation or executable mappings.
// Only the already open model (stdin) and result pipe (stdout) carry data.
static bool isolate() {
    if (!limitResource(RLIMIT_CORE, 0) || !limitResource(RLIMIT_AS, 512UL << 20)
        || !limitResource(RLIMIT_CPU, 5) || !limitResource(RLIMIT_FSIZE, 0)
        || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return false;
    auto ctx = seccomp_init(SCMP_ACT_ERRNO(EPERM));
    if (!ctx) return false;
    for (int call : {SCMP_SYS(brk), SCMP_SYS(munmap), SCMP_SYS(mremap),
                     SCMP_SYS(madvise), SCMP_SYS(futex), SCMP_SYS(clock_gettime),
                     SCMP_SYS(rt_sigreturn), SCMP_SYS(exit), SCMP_SYS(exit_group)}) {
        if (seccomp_rule_add(ctx, SCMP_ACT_ALLOW, call, 0)) return false;
    }
    for (int call : {SCMP_SYS(mmap), SCMP_SYS(mprotect)}) {
        if (seccomp_rule_add(ctx, SCMP_ACT_ALLOW, call, 1,
                             SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0))) return false;
    }
    for (int call : {SCMP_SYS(read), SCMP_SYS(lseek), SCMP_SYS(fstat)}) {
        if (seccomp_rule_add(ctx, SCMP_ACT_ALLOW, call, 1, SCMP_A0(SCMP_CMP_EQ, 0))) return false;
    }
    if (seccomp_rule_add(ctx, SCMP_ACT_ALLOW, SCMP_SYS(write), 1,
                         SCMP_A0(SCMP_CMP_EQ, 1)) || seccomp_load(ctx)) return false;
    seccomp_release(ctx);
    return true;
}

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    const bool isStl = std::strcmp(argv[1], "stl") == 0;
    if (!isStl && std::strcmp(argv[1], "3mf")) return 1;
    struct stat info;
    if (fstat(0, &info) || !S_ISREG(info.st_mode) || info.st_size > maxFileBytes
        || (fcntl(0, F_GETFL) & O_ACCMODE) != O_RDONLY) return 1;
    QFile file;
    if (!file.open(0, QIODevice::ReadOnly | QIODevice::Unbuffered)) return 1;
    if (close_range(2, ~0U, 0) || !isolate()) return 1;
    // Fail closed if basic isolation checks ever stop working.
    if (::open("/", O_RDONLY) != -1 || errno != EPERM
        || socket(AF_INET, SOCK_STREAM, 0) != -1 || errno != EPERM) _exit(2);
    auto mesh = parse(file, isStl);
    if (mesh.empty()) _exit(3);
    const char *data = reinterpret_cast<const char *>(mesh.data());
    size_t remaining = mesh.size() * sizeof(Face);
    while (remaining) {
        auto n = write(1, data, remaining);
        if (n <= 0) _exit(4);
        data += n;
        remaining -= n;
    }
    _exit(0);
}
