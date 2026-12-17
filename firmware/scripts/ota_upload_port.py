import os
import re

Import("env")

host = os.environ.get("OTA_HOST", "")
if not re.fullmatch(r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?", host):
    raise RuntimeError("OTA_HOST が未設定または不正です。tools/ota_upload.py を使ってください")
env.Replace(UPLOAD_PORT=host + ".local")
