package com.remotephone

/** Called on the main thread. A new session gets a fresh budget. */
internal class RetryBudget {
    private val attempts = ArrayDeque<Long>()

    fun take(nowMs: Long): Boolean {
        while (attempts.isNotEmpty() && nowMs - attempts.first() >= 60_000L) attempts.removeFirst()
        if (attempts.size >= 3) return false
        attempts.addLast(nowMs)
        return true
    }
}
