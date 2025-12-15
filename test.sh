#!/bin/bash

# Simple functional test suite for kv_daemon
# Assumes kv_daemon and kv_client are built in current directory

DAEMON=./kv_daemon
CLIENT=./kv_client
STORAGE_FILE=/tmp/key_val_store_0.bin

echo "=============================="
echo "Starting KV Store Test Suite"
echo "=============================="

# Cleanup
echo "[TEST] Cleaning up old state"
pkill kv_daemon 2>/dev/null
rm -f /tmp/key_val_store_*.bin
sleep 1

# Start daemon
echo "[TEST] Starting daemon"
$DAEMON &
DAEMON_PID=$!
sleep 1

# Basic PUT / GET
echo "[TEST] PUT key1 -> value1"
OUT=$($CLIENT PUT key1 value1)
echo "  Output: $OUT"

echo "[TEST] GET key1"
OUT=$($CLIENT GET key1)
echo "  Output: $OUT"

# Overwrite existing key
echo "[TEST] PUT key1 -> value2 (overwrite)"
OUT=$($CLIENT PUT key1 value2)
echo "  Output: $OUT"

echo "[TEST] GET key1"
OUT=$($CLIENT GET key1)
echo "  Output: $OUT"

# Multiple keys
echo "[TEST] PUT key2 -> hello"
$CLIENT PUT key2 hello >/dev/null

echo "[TEST] PUT key3 -> world"
$CLIENT PUT key3 world >/dev/null

echo "[TEST] GET key2"
$CLIENT GET key2

echo "[TEST] GET key3"
$CLIENT GET key3

# Delete test
echo "[TEST] DELETE key2"
OUT=$($CLIENT DEL key2)
echo "  Output: $OUT"

echo "[TEST] GET key2 (should be NOT_FOUND)"
OUT=$($CLIENT GET key2)
echo "  Output: $OUT"

# Kill daemon (simulate crash)
echo "[TEST] Killing daemon to test persistence"
kill -9 $DAEMON_PID
sleep 1

# Restart daemon
echo "[TEST] Restarting daemon"
$DAEMON &
DAEMON_PID=$!
sleep 1

# Persistence check
echo "[TEST] GET key1 after restart (should persist)"
OUT=$($CLIENT GET key1)
echo "  Output: $OUT"

echo "[TEST] GET key3 after restart (should persist)"
OUT=$($CLIENT GET key3)
echo "  Output: $OUT"

echo "[TEST] GET key2 after restart (should NOT_FOUND)"
OUT=$($CLIENT GET key2)
echo "  Output: $OUT"

# Inspect raw storage file
echo "[TEST] Inspecting raw storage file (not human-readable)"
ls -l $STORAGE_FILE
echo "Raw content (first 128 bytes):"
head -c 128 $STORAGE_FILE | hexdump -C

# Cleanup
echo "[TEST] Stopping daemon"
kill -9 $DAEMON_PID

echo "=============================="
echo "All tests completed"
echo "=============================="
