#include "media.h"
#include <QAudioDevice>
#include <QElapsedTimer>
#include <QMediaDevices>
#include <cmath>
#include <utility>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}

namespace rp {
double Pacer::hold(quint32 timestamp, double nowMs) {
    double delta = nowMs - timestamp;
    if (!started || std::abs(lead - delta) > 1000)
        lead = delta;
    started = true;
    lead = qMin(lead + 0.2, delta);
    return qMax(0., lead + 8. - delta);
}

Decoder::~Decoder() {
    stop();
}
void Decoder::stop() {
    {
        QMutexLocker guard(&mutex);
        stopping = true;
        ready.wakeOne();
    }
    wait();
    queue.clear();
    latest = {};
    config.clear();
    stopping = false;
    overflow = false;
}
// Coalesce GUI notifications so a busy window can never accumulate a queue of RGB images.
void Decoder::publish(QImage frame) {
    bool notify;
    {
        QMutexLocker guard(&mutex);
        notify = latest.isNull();
        latest = std::move(frame);
    }
    if (notify)
        emit imageReady();
}
QImage Decoder::takeImage() {
    QMutexLocker guard(&mutex);
    return std::exchange(latest, QImage{});
}
void Decoder::feed(int type, quint32 ts, QByteArray data) {
    QMutexLocker guard(&mutex);
    if (type == 0) {
        config = std::move(data);
        queue.clear();
        return;
    }
    if (type != 1 && type != 2)
        return;
    if (type == 1) {
        if (queue.size() >= 3)
            queue.clear();
        data.prepend(config);
    }
    if (queue.size() >= 32) {
        // A delta is never useful once its reference frames have been lost.
        queue.clear();
        overflow = true;
    }
    queue.enqueue({type, ts, std::move(data)});
    ready.wakeOne();
}
struct Codec {
    const AVCodec* h264 = avcodec_find_decoder(AV_CODEC_ID_H264);
    AVCodecContext* ctx = avcodec_alloc_context3(h264);
    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    SwsContext* scaler = nullptr;
    // One being painted, one waiting for the GUI, one writable by the decoder.
    QImage buffers[3];
    ~Codec() {
        sws_freeContext(scaler);
        av_frame_free(&frame);
        av_packet_free(&pkt);
        avcodec_free_context(&ctx);
    }
    bool init() {
        if (!ctx || !h264 || !frame || !pkt)
            return false;
        ctx->thread_count = 2;
        ctx->thread_type = FF_THREAD_SLICE;
        ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
        ctx->max_pixels = 4096LL * 4096;
        return avcodec_open2(ctx, h264, nullptr) >= 0;
    }
    QImage convert() {
        auto w = frame->width, h = frame->height;
        if (w <= 0 || h <= 0 || w > 8192 || h > 8192)
            return {};
        scaler = sws_getCachedContext(scaler, w, h, AVPixelFormat(frame->format), w, h, AV_PIX_FMT_BGRA,
                                      SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
        QImage* target = nullptr;
        for (auto& slot : buffers) {
            if (slot.isNull() || slot.isDetached()) {
                if (slot.size() != QSize(w, h))
                    slot = QImage(w, h, QImage::Format_RGB32);
                target = &slot;
                break;
            }
        }
        if (!scaler || !target || target->isNull())
            return {};
        auto& image = *target;
        uint8_t* dest[4] = {image.bits()};
        int stride[4] = {int(image.bytesPerLine())};
        if (sws_scale(scaler, frame->data, frame->linesize, 0, h, dest, stride) != h)
            return {};
        return image;
    }
};
void Decoder::run() {
    Codec codec;
    if (!codec.init()) {
        emit error("H.264 decoder unavailable");
        return;
    }
    bool keyed = false;
    QElapsedTimer clock;
    clock.start();
    qint64 lastRequest = -1000;
    Pacer pacer;
    auto request = [&] {
        if (clock.elapsed() - lastRequest >= 1000) {
            lastRequest = clock.elapsed();
            emit needKey();
        }
    };
    for (;;) {
        Packet p;
        bool behind = false;
        {
            QMutexLocker guard(&mutex);
            while (queue.isEmpty() && !stopping)
                ready.wait(&mutex);
            if (stopping)
                return;
            p = queue.dequeue();
            behind = overflow;
            overflow = false;
        }
        if (behind) {
            keyed = false;
            avcodec_flush_buffers(codec.ctx);
            request();
        }
        if (p.type == 1)
            keyed = true;
        if (!keyed)
            continue;
        // av_new_packet supplies FFmpeg's required zero padding beyond the payload.
        av_packet_unref(codec.pkt);
        if (av_new_packet(codec.pkt, int(p.data.size())) < 0) {
            emit error("Could not allocate video packet");
            return;
        }
        memcpy(codec.pkt->data, p.data.constData(), p.data.size());
        if (avcodec_send_packet(codec.ctx, codec.pkt) < 0) {
            keyed = false;
            request();
            continue;
        }
        int result;
        while ((result = avcodec_receive_frame(codec.ctx, codec.frame)) >= 0) {
            // Reference frames must still be decoded, but we can skip RGB conversion when behind.
            {
                QMutexLocker guard(&mutex);
                if (stopping)
                    return;
                if (queue.size() > 3) {
                    av_frame_unref(codec.frame);
                    continue;
                }
            }
            auto frame = codec.convert();
            av_frame_unref(codec.frame);
            if (frame.isNull()) {
                request();
                continue;
            }
            const auto ms = pacer.hold(p.timestamp, clock.nsecsElapsed() / 1e6);
            {
                QMutexLocker guard(&mutex);
                if (ms >= 1 && queue.isEmpty() && !stopping)
                    ready.wait(&mutex, qRound(ms));
                if (stopping)
                    return;
                if (queue.size() > 3)
                    continue;
            }
            publish(std::move(frame));
        }
        if (result != AVERROR(EAGAIN)) {
            keyed = false;
            request();
        }
    }
}

void Audio::enable(bool on) {
    if (!on) {
        pump.stop();
        queue.clear();
        device = nullptr;
        if (sink)
            sink->reset();
        sink.reset();
        return;
    }
    if (device)
        return;
    QAudioFormat f;
    f.setSampleRate(44100);
    f.setChannelCount(2);
    f.setSampleFormat(QAudioFormat::Int16);
    auto output = QMediaDevices::defaultAudioOutput();
    if (!output.isFormatSupported(f))
        return;
    sink = std::make_unique<QAudioSink>(output, f);
    sink->setBufferSize(16384);
    device = sink->start();
    if (!device)
        return;
    connect(&pump, &QTimer::timeout, this, &Audio::drain, Qt::UniqueConnection);
    pump.setSingleShot(true);
}
void Audio::enqueue(QQueue<QByteArray>& q, QByteArray bytes) {
    if (q.size() >= 4)
        q.clear();
    q.enqueue(std::move(bytes));
}
void Audio::feed(QByteArray pcm) {
    if (!device || pcm.isEmpty() || pcm.size() % 4)
        return;
    enqueue(queue, std::move(pcm));
    drain();
}
void Audio::drain() {
    while (device && !queue.isEmpty()) {
        auto& head = queue.head();
        auto n = qMin<qint64>(sink->bytesFree(), head.size());
        if (n < 4)
            break;
        auto used = device->write(head.constData(), n - n % 4);
        if (used <= 0)
            break;
        head.remove(0, used);
        if (head.isEmpty())
            queue.dequeue();
    }
    if (queue.isEmpty())
        pump.stop();
    else if (device && !pump.isActive())
        pump.start(8);
}
} // namespace rp
