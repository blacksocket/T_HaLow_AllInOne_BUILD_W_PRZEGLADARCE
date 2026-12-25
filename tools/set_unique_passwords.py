#!/usr/bin/env python3
"""Generate private per-build WiFi/admin credentials, save to build artifact."""
from pathlib import Path
import secrets
import re
cfg = Path('include/config.h')
text = cfg.read_text()
wifi = secrets.token_urlsafe(18)
admin = secrets.token_urlsafe(22)
for name, value in [('PANEL_AP_PASSWORD', wifi), ('PANEL_ADMIN_PASS', admin)]:
    p = rf'(^#define\s+{name}\s+)"[^"]*"'
    text, count = re.subn(p, lambda m: m.group(1) + '"' + value + '"', text, flags=re.MULTILINE)
    if count != 1: raise RuntimeError(f'Cannot set {name}')
cfg.write_text(text)
Path('dist').mkdir(exist_ok=True)
Path('dist/ACCESS_CREDENTIALS.txt').write_text(
    'T-HaLow All-in-One - hasla wygenerowane dla tej kompilacji\n'
    'WiFi SSID: THaLow-Panel\n'
    f'WiFi password: {wifi}\n'
    'Panel URL: http://192.168.4.1\n'
    'Panel user: admin\n'
    f'Panel password: {admin}\n'
    'Zachowaj plik prywatnie. Kazda nowa kompilacja wygeneruje nowe hasla.\n'
)
