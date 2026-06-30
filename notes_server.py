#!/usr/bin/env python3
from http.server import HTTPServer, BaseHTTPRequestHandler
from urllib.parse import parse_qs, urlparse
import os

NOTES_FILE = '/home/bilbo/projects/pocketbook-weather/notes.txt'

class NotesHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        try:
            with open(NOTES_FILE, 'r') as f:
                notes = f.read()
        except:
            notes = ''

        html = f'''<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>PocketBook Notlar</title>
<style>
body {{ font-family: sans-serif; max-width: 500px; margin: 20px auto; padding: 0 20px; }}
textarea {{ width: 100%; height: 150px; font-size: 16px; padding: 8px; box-sizing: border-box; }}
button {{ width: 100%; padding: 12px; font-size: 18px; background: #333; color: #fff; border: none; border-radius: 4px; margin-top: 8px; }}
</style>
</head>
<body>
<h2>📝 PocketBook Notlar</h2>
<p>Her satır ayrı bir not olarak gösterilir. Max 3 satır.</p>
<form method="POST">
<textarea name="notes" placeholder="Her satıra bir not yaz...">{notes}</textarea>
<button type="submit">💾 Kaydet</button>
</form>
</body>
</html>'''
        self.send_response(200)
        self.send_header('Content-Type', 'text/html; charset=utf-8')
        self.end_headers()
        self.wfile.write(html.encode('utf-8'))

    def do_POST(self):
        length = int(self.headers['Content-Length'])
        data = parse_qs(self.rfile.read(length).decode('utf-8'))
        notes = data.get('notes', [''])[0]
        with open(NOTES_FILE, 'w') as f:
            f.write(notes)
        # Regenerate the image AND the native .ibm the device pulls.
        # (No SSH browser push anymore — the device pulls on its own schedule;
        # the note appears on the next refresh / when the device next wakes.)
        os.system('cd /home/bilbo/projects/pocketbook-weather && '
                  'python3 weather_image.py && python3 make_ibm.py')
        self.send_response(303)
        self.send_header('Location', '/')
        self.end_headers()

    def log_message(self, format, *args):
        pass

HTTPServer(('', 8889), NotesHandler).serve_forever()
