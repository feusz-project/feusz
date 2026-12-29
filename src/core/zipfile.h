// SPDX-License-Identifier: GPL-3.0-or-later
// Reading ZIP files (stored or deflated members), such as numpy's NPZ files
// and Excel's workbooks.
#pragma once

#include <QByteArray>
#include <QString>

#include <map>

namespace feusz {

// How much a compressed file may grow. Deflate makes data up to 1032 times
// smaller, so a small file could otherwise use up the memory. (Real data
// that shrink as much are nearly all the same value.)
class GrowthLimit {
public:
    // `why`: what is thrown (feusz::Error) once there is too much
    GrowthLimit(qsizetype fileSize, QString why);
    // the members' bytes, and the arrays made of them
    void addUnpacked(qsizetype size) { take(m_unpacked, double(size)); }
    void addDecoded(qsizetype count, qsizetype elementSize) {
        take(m_decoded, double(count) * double(elementSize));
    }

private:
    void take(double& left, double size) const;
    double m_unpacked, m_decoded; // (left)
    QString m_why;
};

class ZipFile {
public:
    struct Member {
        qsizetype dataAt = 0, packedSize = 0, size = 0;
        quint32 crc = 0;
        int method = 0;
    };
    // Reads the list of members. Throws feusz::Error with `notThis` if
    // `bytes` are not a valid ZIP file.
    ZipFile(QByteArray bytes, QString notThis);
    const std::map<QString, Member>& members() const { return m_members; }
    qsizetype fileSize() const { return m_bytes.size(); }
    // the data of member `name`, which exists
    QByteArray read(const QString& name) const;

private:
    QByteArray m_bytes;
    QString m_notThis;
    std::map<QString, Member> m_members;
};

} // namespace feusz
