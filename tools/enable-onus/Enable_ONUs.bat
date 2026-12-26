@echo off
rem  eth0, eth1 = the gateway ports the ONUs are plugged into. Change them, and the addresses, to match yours.

(
rem  First ONU: 192.168.0.1 on eth0
echo ip addr add dev eth0 local 192.168.0.2/24
echo iptables -t nat -A POSTROUTING -o eth0 -d 192.168.0.0/24 -j SNAT --to 192.168.0.2
rem  Second ONU: 192.168.2.1 on eth1
echo ip addr add dev eth1 local 192.168.2.2/24
echo iptables -t nat -A POSTROUTING -o eth1 -d 192.168.2.0/24 -j SNAT --to 192.168.2.2
) > "%TEMP%\Enable_ONUs.txt"

rem  putty.exe has to be in the same folder as this file.
rem  Gateway address after root@, its SSH password after -pw
"%~dp0putty.exe" -ssh root@192.168.1.1 -pw password -m "%TEMP%\Enable_ONUs.txt"
