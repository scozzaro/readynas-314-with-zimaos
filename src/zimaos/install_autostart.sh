#!/usr/bin/env bash
set -e
if [ -f /etc/rc.local ] && ! grep -q "update_lcd_ip.sh" /etc/rc.local; then
sed -i '/^exit 0/i /media/readynas/rn314_zimaos/rn314_zimaos/update_lcd_ip.sh' /etc/rc.local
fi
