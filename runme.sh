#!/bin/bash
make > /dev/null || { echo "Сборка не удалась"; exit 1; }

MYINIT_BIN="$(pwd)/myinit"
CONFIG="$(pwd)/test.conf"
CONFIG2="$(pwd)/test2.conf"

touch /tmp/in1 /tmp/in2 /tmp/in3 /tmp/in4
touch /tmp/out1 /tmp/out2 /tmp/out3 /tmp/out4

cat > "$CONFIG" <<EOF
/bin/sleep 100 /tmp/in1 /tmp/out1
/bin/sleep 200 /tmp/in2 /tmp/out2
/bin/sleep 300 /tmp/in3 /tmp/out3
EOF

cat > "$CONFIG2" <<EOF
/bin/sleep 400 /tmp/in4 /tmp/out4
EOF

"$MYINIT_BIN" "$CONFIG"
sleep 1

echo " Три процесса запущены "
ps aux | grep sleep | grep -v grep

PID2=$(pgrep -f "sleep 200")
echo ""
echo "Убиваем процесс $PID2 (sleep 200)"
pkill -f "sleep 200"
sleep 2

echo ""
echo " После рестарта должно снова быть три "
ps aux | grep sleep | grep -v grep

cp "$CONFIG2" "$CONFIG"
echo ""
echo "Шлём SIGHUP myinit"
pkill -HUP myinit
sleep 1

echo ""
echo " После SIGHUP должен быть один процесс "
ps aux | grep sleep | grep -v grep

echo ""
echo " Лог myinit "
cat /tmp/myinit.log