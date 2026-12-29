// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/zipfile.h"

#include "core/error.h"
#include "core/inflate.h"

#include <algorithm>
#include <limits>

namespace feusz {

namespace {
constexpr double kMib = 1024 * 1024;
constexpr double kMaxRatio = 200;

// the little-endian unsigned integer of sizeof(T) bytes at `at` in `b`,
// which the caller has checked holds them. (Byte by byte: GCC's
// -Warray-bounds cannot see that check and warns that qFromLittleEndian()
// reads past the 1-byte buffer an empty QByteArray points to.)
template <typename T>
T littleEndianAt(const QByteArray& b, qsizetype at) {
    T v = 0;
    for (qsizetype i = qsizetype(sizeof(T)) - 1; i >= 0; --i)
        v = T(v << 8) | T(uchar(b.at(at + i)));
    return v;
}

} // namespace

GrowthLimit::GrowthLimit(qsizetype fileSize, QString why)
    : m_unpacked(std::max(512 * kMib, kMaxRatio * double(fileSize))),
      m_decoded(std::max(2048 * kMib, kMaxRatio * double(fileSize))), m_why(std::move(why)) {}

void GrowthLimit::take(double& left, double size) const {
    left -= size;
    if (left < 0)
        throw Error(m_why);
}

ZipFile::ZipFile(QByteArray bytes, QString notThis)
    : m_bytes(std::move(bytes)), m_notThis(std::move(notThis)) {
    auto u16 = [&](qsizetype at) {
        if (at < 0 || at + 2 > m_bytes.size())
            throw Error(m_notThis);
        return qsizetype(littleEndianAt<quint16>(m_bytes, at));
    };
    auto u32 = [&](qsizetype at) {
        if (at < 0 || at + 4 > m_bytes.size())
            throw Error(m_notThis);
        return qsizetype(littleEndianAt<quint32>(m_bytes, at));
    };
    // (ZIP64 values: offsets and sizes within the file, or at most
    // `limit`)
    auto u64 = [&](qsizetype at, quint64 limit = 0) {
        if (at < 0 || at + 8 > m_bytes.size())
            throw Error(m_notThis);
        const quint64 v = littleEndianAt<quint64>(m_bytes, at);
        if (v > std::max(limit, quint64(m_bytes.size())))
            throw Error(m_notThis);
        return qsizetype(v);
    };
    // the end of central directory record, searched from the end
    qsizetype eocd = -1;
    for (qsizetype i = m_bytes.size() - 22; i >= 0 && i >= m_bytes.size() - 22 - 65535; --i)
        if (u32(i) == 0x06054b50) {
            eocd = i;
            break;
        }
    if (eocd < 0)
        throw Error(m_notThis);
    qsizetype entries = u16(eocd + 10);
    qsizetype at = u32(eocd + 16);
    // ZIP64 (APPNOTE 4.3.14-15; Python's zipfile writes it for files
    // over 2 GB, or with more than 65535 members): the record its locator,
    // just before the end record, points to
    if ((entries == 0xffff || at == 0xffffffff) && eocd >= 20 && u32(eocd - 20) == 0x07064b50) {
        const qsizetype z64 = u64(eocd - 12);
        if (u32(z64) != 0x06064b50)
            throw Error(m_notThis);
        entries = u64(z64 + 32);
        at = u64(z64 + 48);
    }
    qsizetype stored = 0;
    for (qsizetype e = 0; e < entries; ++e) {
        if (u32(at) != 0x02014b50)
            throw Error(m_notThis);
        const qsizetype method = u16(at + 10);
        const quint32 crc = quint32(u32(at + 16));
        qsizetype csize = u32(at + 20), usize = u32(at + 24);
        const qsizetype nameLen = u16(at + 28), extraLen = u16(at + 30),
                        commentLen = u16(at + 32);
        qsizetype local = u32(at + 42);
        const QString name = QString::fromUtf8(m_bytes.mid(at + 46, nameLen));
        // ZIP64: the sizes and offset too large for 32 bits, in that
        // order, in the extra field of ID 1 (APPNOTE 4.5.3)
        if (csize == 0xffffffff || usize == 0xffffffff || local == 0xffffffff) {
            bool found = false;
            for (qsizetype x = at + 46 + nameLen; x + 4 <= at + 46 + nameLen + extraLen;
                 x += 4 + u16(x + 2)) {
                if (u16(x) != 1)
                    continue;
                qsizetype p = x + 4;
                for (qsizetype* v : {&usize, &csize, &local})
                    if (*v == 0xffffffff) {
                        // (the data, once inflated, may be larger than
                        // the file)
                        *v = u64(p,
                                 v == &usize ? quint64(std::numeric_limits<qsizetype>::max()) : 0);
                        p += 8;
                    }
                found = true;
                break;
            }
            if (!found)
                throw Error(m_notThis);
        }
        at += 46 + nameLen + extraLen + commentLen;
        if (method != 0 && method != 8) // (stored, or deflated)
            throw Error(m_notThis + QStringLiteral(": compressed in a way that is not supported"));
        if (u32(local) != 0x04034b50)
            throw Error(m_notThis);
        const qsizetype dataAt = local + 30 + u16(local + 26) + u16(local + 28);
        if (dataAt + csize > m_bytes.size())
            throw Error(m_notThis);
        // (members do not share data, which would multiply them)
        stored += csize;
        if (stored > m_bytes.size())
            throw Error(m_notThis);
        m_members[name] = {dataAt, csize, usize, crc, int(method)};
    }
}

QByteArray ZipFile::read(const QString& name) const {
    const Member& m = m_members.at(name);
    QByteArray data = m_bytes.mid(m.dataAt, m.packedSize);
    if (m.method == 8)
        data = inflateRaw(data, m.size);
    if (data.size() != m.size || crc32(data) != m.crc)
        throw Error(m_notThis);
    return data;
}

} // namespace feusz
