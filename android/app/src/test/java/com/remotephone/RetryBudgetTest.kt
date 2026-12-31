package com.remotephone

import org.junit.Assert.*
import org.junit.Test

class RetryBudgetTest {
    @Test fun preventsRestartLoopAndExpiresOnlyOldFailures() {
        val retries = RetryBudget()
        for (time in listOf(0L, 200L, 400L)) assertTrue(retries.take(time))
        assertFalse(retries.take(59999))
        assertTrue(retries.take(60000))
        assertFalse(retries.take(60199))
        assertTrue(retries.take(60200))
        assertTrue(RetryBudget().take(60200))
    }
}
