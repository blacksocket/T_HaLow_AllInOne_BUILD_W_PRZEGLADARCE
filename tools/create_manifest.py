#!/usr/bin/env python3
"""Generate ESP Web Tools manifest for manually hosted HTTPS installer."""
from pathlib import Path
import json
name='T_HaLow_FACTORY_FLASH_0x0.bin'
if not (Path('dist')/name).exists(): raise SystemExit('Merged firmware not found')
data={
    'name':'T-HaLow All-in-One (PROTOTYPE)',
    'version':'0.1.0-experimental',
    'new_install_prompt_erase': True,
    'builds':[{'chipFamily':'ESP32-S3','parts':[{'path':name,'offset':0}]}],
}
(Path('dist')/'manifest.json').write_text(json.dumps(data, indent=2)+'\n')
(Path('dist')/'index.html').write_text('<!doctype html><html lang="pl"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>T-HaLow - instalator prototypu</title><style>body{font:16px system-ui;max-width:740px;margin:50px auto;padding:15px;line-height:1.55}aside{background:#ffedd5;border:1px solid #fdba74;padding:16px}esp-web-install-button{display:block;margin:30px 0}</style><h1>T-HaLow All-in-One (prototyp)</h1><aside><b>UWAGA:</b> instalacja nadpisuje program ESP32-S3. Przed instalacja zrob backup fabrycznego firmware. Kamera OV5640 dla XIAO nie ma potwierdzonego pinoutu FPC. To oprogramowanie nie zostalo sprawdzone na rzeczywistej plytce.</aside><script type="module" src="https://unpkg.com/esp-web-tools@10/dist/web/install-button.js"></script><esp-web-install-button manifest="manifest.json"><button slot="activate">Polacz i zainstaluj</button></esp-web-install-button><p>Wymagany Chrome / Edge, USB i hosting HTTPS.</p></html>')
