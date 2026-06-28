#!/bin/sh
LOG="/mnt/ext1/ssh-debug.txt"
echo "=== Starting ===" > $LOG
killall dropbear >> $LOG 2>&1
sleep 1
mkdir -p /tmp/dropbear

# Generate host key with: dropbearkey -t rsa -f /tmp/pb_host_key
# Then encode with: base64 -i /tmp/pb_host_key | tr -d '\n'
# Paste the result below:
echo "YOUR_BASE64_HOST_KEY_HERE" | base64 -d > /tmp/dropbear/rsa_host_key
chmod 600 /tmp/dropbear/rsa_host_key

# Replace with your allowed IPs (-G flag)
setsid /sbin/dropbear -B -G YOUR_IP_HERE -p 2222 -r /tmp/dropbear/rsa_host_key >> $LOG 2>&1 &
echo "dropbear PID: $!" >> $LOG
echo "Done" >> $LOG
