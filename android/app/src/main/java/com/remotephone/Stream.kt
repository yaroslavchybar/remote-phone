package com.remotephone

import java.nio.ByteBuffer

internal object Stream {
    // Keep the video budget proportional to the encoded picture, including after a downscale.
    fun bitrate(width: Int, height: Int, requested: Int): Int =
        if (requested > 0) requested.coerceIn(1_000_000, 40_000_000)
        else (width.toLong() * height * 10).coerceIn(4_000_000, 20_000_000).toInt()

    // One owned array per packet. MediaCodec and AudioRecord can reuse their buffers immediately.
    fun packet(type: Byte, timestamp: Int, payload: ByteBuffer): ByteArray =
        ByteBuffer.allocate(9 + payload.remaining())
            .put(type).putInt(timestamp).putInt(payload.remaining()).put(payload).array()
}

// Keep only a short, complete chain of reference frames. A partial chain is unusable.
internal class VideoReplay {
    private val frames = ArrayList<ByteArray>()
    private var bytes = 0

    fun clear() {
        frames.clear()
        bytes = 0
    }

    fun append(frame: ByteArray, key: Boolean) {
        if (key) clear() else if (frames.isEmpty()) return
        if (frames.size >= 8 || frame.size > 512 * 1024 - bytes) {
            clear()
            return
        }
        frames.add(frame)
        bytes += frame.size
    }

    fun replay(send: (ByteArray) -> Unit): Boolean {
        frames.forEach(send)
        return frames.isNotEmpty()
    }
}
