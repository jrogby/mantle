#!/bin/bash
# Test pipeline start/stop with logging

echo "Starting movid..."
./movid > /tmp/movid_test.log 2>&1 &
MOVID_PID=$!
echo "Movid PID: $MOVID_PID"

sleep 3

echo ""
echo "Creating Image module..."
curl -s "http://localhost:7500/pipeline/create?objectname=Image"
echo ""

sleep 1

echo ""
echo "Starting pipeline..."
curl -s "http://localhost:7500/pipeline/start"
echo ""

sleep 2

echo ""
echo "Stopping pipeline..."
curl -s "http://localhost:7500/pipeline/stop"
echo ""

sleep 1

echo ""
echo "=== Movid Log ==="
cat /tmp/movid_test.log

kill $MOVID_PID 2>/dev/null
wait $MOVID_PID 2>/dev/null

echo ""
echo "Test complete"
