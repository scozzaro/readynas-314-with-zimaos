#!/usr/bin/env bash
# Script persistente per ZimaOS (/media/readynas/rn314_zimaos/update_lcd_ip.sh)
# Carica rn314.ko se non attivo e aggiorna il display LCD 16x2 con l'IP di enp1s0

MOD_PATH="/media/readynas/rn314_zimaos/rn314.ko"
IFACE="enp1s0"

if ! lsmod | grep -q "^rn314 "; then
    if [ -f "$MOD_PATH" ]; then
        insmod "$MOD_PATH" || exit 1
        sleep 1
    else
        echo "Modulo non trovato in $MOD_PATH"
        exit 1
    fi
fi

IP_LAN=$(ip -4 -o addr show dev "$IFACE" scope global 2>/dev/null | awk '{print $4}' | cut -d/ -f1)
[ -z "$IP_LAN" ] && IP_LAN="No IP"

if [ -e /dev/lcd ]; then
    # Riga 1: ReadyNAS RN314 | Riga 2: IP LAN (es. 192.168.1.123)
    printf '\e[2J%-16.16s\n%-16.16s' "ReadyNAS RN314" "$IP_LAN" > /dev/lcd
fi
