package com.remotephone

import org.junit.Assert.*
import org.junit.Test
import java.nio.ByteBuffer

class StreamTest {
    @Test fun bitrateFollowsSizeAndHonorsExplicitOverrides() {
        assertEquals(4_608_000, Stream.bitrate(480, 960, 0))
        assertEquals(10_368_000, Stream.bitrate(1440, 720, 0))
        assertEquals(20_000_000, Stream.bitrate(2160, 3840, 0))
        assertEquals(4_000_000, Stream.bitrate(240, 480, 0))
        assertEquals(1_000_000, Stream.bitrate(720, 1440, 100))
        assertEquals(40_000_000, Stream.bitrate(720, 1440, Int.MAX_VALUE))
        assertEquals(7_000_000, Stream.bitrate(720, 1440, 7_000_000))
    }

    @Test fun packetOwnsOnlyTheSelectedRangeWithBigEndianHeader() {
        for (b in listOf(ByteBuffer.allocateDirect(5), ByteBuffer.allocate(5))) {
            b.put(byteArrayOf(9, 8, 7, 6, 5))
            b.position(1)
            b.limit(4)
            val packet = Stream.packet(17, 0x81234567.toInt(), b)
            b.put(2, 0)
            assertArrayEquals(byteArrayOf(17, -127, 35, 69, 103, 0, 0, 0, 3, 8, 7, 6), packet)
        }
    }

    @Test fun replayIsBoundedAndNeverStartsOnADelta() {
        val replay = VideoReplay()
        val received = mutableListOf<Int>()
        fun play() = replay.replay { received.add(it[0].toInt()) }
        replay.append(byteArrayOf(1), false)
        assertFalse(play())
        for (i in 1..8) replay.append(byteArrayOf(i.toByte()), i == 1)
        assertTrue(play())
        assertEquals((1..8).toList(), received)
        replay.append(byteArrayOf(9), false)
        replay.append(byteArrayOf(10), false)
        assertFalse(play())
        replay.append(ByteArray(512 * 1024), true)
        replay.append(byteArrayOf(1), false)
        assertFalse(play())
        replay.append(ByteArray(512 * 1024 + 1), true)
        assertFalse(play())
        replay.append(byteArrayOf(2), true)
        replay.append(byteArrayOf(3), true)
        assertTrue(play())
        assertEquals(3, received.last())
        replay.clear()
        assertFalse(play())
    }
}
