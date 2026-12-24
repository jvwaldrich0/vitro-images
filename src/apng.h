// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "decoder.h"

// Animated PNG, which Qt reads as a still image.
class Apng : public Decoder::Movie
{
public:
    static bool is(const QByteArray &start); // from the first bytes of the file
    static std::unique_ptr<Apng> parse(const QByteArray &file); // nothing when it is broken
    Frame next() override;

private:
    struct Part {
        QRect rect;
        int wait = 0;
        uchar dispose = 0, blend = 0;
        QByteArray data;
    };
    QByteArray m_header, m_shared; // IHDR, and the chunks for all frames
    QSize m_size;
    QList<Part> m_parts;
    qsizetype m_at = 0;
    QImage m_canvas, m_before;
};
