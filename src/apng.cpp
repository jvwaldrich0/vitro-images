// SPDX-License-Identifier: GPL-3.0-or-later
#include "apng.h"

#include <QColorSpace>
#include <QPainter>
#include <QtEndian>
#include <array>

static const QByteArray Signature("\x89PNG\r\n\x1a\n", 8);

static quint32 crc(const QByteArray &data)
{
    static const auto table = [] {
        std::array<quint32, 256> t;
        for (quint32 n = 0; n < 256; ++n) {
            quint32 c = n;
            for (int k = 0; k < 8; ++k)
                c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[n] = c;
        }
        return t;
    }();
    quint32 c = 0xffffffffu;
    for (const char byte : data)
        c = table[(c ^ uchar(byte)) & 0xff] ^ (c >> 8);
    return ~c;
}

static QByteArray number(quint32 n)
{
    QByteArray bytes(4, 0);
    qToBigEndian(n, bytes.data());
    return bytes;
}

static QByteArray chunk(const QByteArray &type, const QByteArray &data)
{
    return number(data.size()) + type + data + number(crc(type + data));
}

// Goes through the chunks until "each" says that it is enough. False when the file is broken.
template<typename F>
static bool walk(const QByteArray &file, F each)
{
    if (!file.startsWith(Signature))
        return false;
    for (qsizetype at = 8; at + 12 <= file.size();) {
        const quint32 length = qFromBigEndian<quint32>(file.constData() + at);
        if (length > quint32(file.size() - at - 12))
            return false;
        if (!each(file.mid(at + 4, 4), file.mid(at + 8, length)))
            return true;
        at += 12 + qsizetype(length);
    }
    return false;
}

bool Apng::is(const QByteArray &start)
{
    bool found = false;
    walk(start, [&](const QByteArray &type, const QByteArray &) {
        found = type == "acTL";
        return !found && type != "IDAT";
    });
    return found;
}

std::unique_ptr<Apng> Apng::parse(const QByteArray &file)
{
    auto movie = std::make_unique<Apng>();
    bool pixels = false, good = true;
    const bool whole = walk(file, [&](const QByteArray &type, const QByteArray &data) {
        if (type == "IHDR" && data.size() == 13) {
            movie->m_header = data;
            const quint32 w = qFromBigEndian<quint32>(data.constData()), h = qFromBigEndian<quint32>(data.constData() + 4);
            good = w > 0 && h > 0 && w <= 32768 && h <= 32768;
            movie->m_size = QSize(w, h);
        } else if (type == "fcTL") {
            if (data.size() != 26)
                return good = false;
            const auto word = [&](int at) { return qFromBigEndian<quint32>(data.constData() + at); };
            const auto half = [&](int at) { return qFromBigEndian<quint16>(data.constData() + at); };
            const quint64 w = word(4), h = word(8), x = word(12), y = word(16);
            if (!w || !h || x + w > quint64(movie->m_size.width()) || y + h > quint64(movie->m_size.height()))
                return good = false;
            const int under = half(22) ? half(22) : 100;
            movie->m_parts.append({QRect(x, y, w, h), int(1000 * half(20) / under), uchar(data[24]), uchar(data[25]), {}});
        } else if (type == "IDAT") {
            pixels = true;
            if (!movie->m_parts.isEmpty()) // else the first image isn't part of the animation
                movie->m_parts.last().data += chunk("IDAT", data);
        } else if (type == "fdAT") {
            if (movie->m_parts.isEmpty() || data.size() < 4)
                return good = false;
            movie->m_parts.last().data += chunk("IDAT", data.mid(4));
        } else if (type != "IEND" && type != "acTL" && !pixels) {
            movie->m_shared += chunk(type, data);
        }
        return good && type != "IEND";
    });
    movie->m_parts.removeIf([](const Part &part) { return part.data.isEmpty(); });
    if (!whole || !good || movie->m_header.isEmpty() || movie->m_parts.isEmpty())
        return nullptr;
    return movie;
}

Decoder::Movie::Frame Apng::next()
{
    if (m_at == 0) {
        m_canvas = QImage(m_size, QImage::Format_ARGB32_Premultiplied);
        if (m_canvas.isNull())
            return {};
        m_canvas.fill(Qt::transparent);
        m_before = {};
    }
    const Part &part = m_parts.at(m_at);
    const QByteArray header = number(part.rect.width()) + number(part.rect.height()) + m_header.mid(8);
    const QImage piece = QImage::fromData(Signature + chunk("IHDR", header) + m_shared + part.data + chunk("IEND", {}), "png");
    if (piece.isNull())
        return {};
    if (part.dispose == 2 && m_at)
        m_before = m_canvas;
    QPainter painter(&m_canvas);
    painter.setCompositionMode(part.blend ? QPainter::CompositionMode_SourceOver : QPainter::CompositionMode_Source);
    painter.drawImage(part.rect.topLeft(), piece);
    painter.end();
    Frame frame{m_canvas, part.wait};
    frame.image.setColorSpace(piece.colorSpace());
    if (part.dispose == 1 || (part.dispose == 2 && !m_at)) {
        QPainter eraser(&m_canvas);
        eraser.setCompositionMode(QPainter::CompositionMode_Clear);
        eraser.fillRect(part.rect, Qt::transparent);
    } else if (part.dispose == 2) {
        m_canvas = m_before;
    }
    m_at = (m_at + 1) % m_parts.size();
    return frame;
}
