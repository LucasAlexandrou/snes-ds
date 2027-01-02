# Stand-in RetroAchievements server for testing SNES DS offline:
#   python3 tools/ra_mock.py   (account tester / secret)
# Switch the "server is down" mode on with `touch /tmp/ra_mock_down` (unlocks and
# leaderboard entries then get HTTP 503, as when the connection is lost), off by
# removing the file. Game 777 has a Rich Presence script and one leaderboard.
# Minimal stand-in for the RetroAchievements server, for testing SNES DS offline.
import json, sys, io, os, urllib.parse, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import struct, zlib
def png(rgb, n=64):
    """a plain square with a disc"""
    rows = b''.join(b'\0' + b''.join(bytes((240, 200, 90) if (x - 32) ** 2 + (y - 32) ** 2 < 400 else rgb) for x in range(n)) for y in range(n))
    c = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    return b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', n, n, 8, 2, 0, 0, 0)) + c(b'IDAT', zlib.compress(rows)) + c(b'IEND', b'')
HOST = "http://127.0.0.1:8099"
unlocked = set()
ACH = [
  dict(ID=101, Title="Hangar", Description="100% Goals and Cash in the Hangar with any Skater", Points=5, MemAddr="1=1.300.", BadgeName="00101"),
  dict(ID=102, Title="School II", Description="Get all the gaps in School II", Points=10, MemAddr="1=1.900.", BadgeName="00102"),
  dict(ID=105, Title="Morph ball data", Description="Work RAM $7E0998 is 8: playing Super Metroid", Points=5, MemAddr="0xH000998=8.60.", BadgeName="00105"),
  dict(ID=103, Title="Never", Description="Can't be had", Points=25, MemAddr="0=1", BadgeName="00103"),
  dict(ID=104, Title="Slow and steady", Description="Play for a while (a measured achievement: shows progress)", Points=3, MemAddr="M:1=1.5000.", BadgeName="00104"),
  # what the real server adds for clients it doesn't know (SNES DS hides it)
  dict(ID=101000001, Title="Warning: Unknown Emulator", Description="Hardcore unlocks cannot be earned using this emulator.", Points=0, MemAddr="1=1", BadgeName="00000"),
] + [dict(ID=110 + i, Title=f"Filler {i}", Description=f"Locked achievement number {i}, to fill the list and test scrolling", Points=i, MemAddr="0=1", BadgeName=f"0011{i}") for i in range(1, 9)]
# the signs in the corner, each on its own: RA_MOCK_SIGNS=106,104 gives a set of only those
SIGNS = [
  dict(ID=106, Title="Untouched", Description="A challenge under way from the third second on, and for good", Points=5, MemAddr="1=1.180._T:0=1", BadgeName="00106"),
  dict(ID=107, Title="On and off", Description="A challenge that comes and goes every second", Points=5, MemAddr="1=1.30._R:1=1.90._T:0=1", BadgeName="00107"),
]
if os.environ.get("RA_MOCK_SIGNS"):
    ACH = [a for a in ACH + SIGNS if str(a["ID"]) in os.environ["RA_MOCK_SIGNS"].split(",")]
DOWN = os.environ.get("RA_MOCK_DOWN", "/tmp/ra_mock_down")
RICH = "Format:Pts\nFormatType=VALUE\n\nDisplay:\nSkating in the hangar, byte 0 is @Pts(0xH0000)\n"
LBOARDS = [dict(ID=501, Title="Hangar high score", Description="The most points in a run", Mem="STA:1=1.30.::CAN:0=1::SUB:1=1.100.::VAL:0xH0000",
                Format="VALUE", LowerIsBetter=False, Hidden=False)]
log = open(os.environ.get("RA_MOCK_LOG", "requests.log"), "a")
class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def reply(self, code, body, ctype="application/json"):
        if isinstance(body, str): body = body.encode()
        self.send_response(code); self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        p = urllib.parse.urlparse(self.path)
        if p.path.startswith("/Badge/") or p.path.startswith("/Images/"):
            time.sleep(0.3); return self.reply(200, png((30, 120, 150) if "Images" in p.path else (200, 60, 90)), "image/png")
        self.handle_rq(urllib.parse.parse_qs(p.query))
    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0)); data = self.rfile.read(n).decode()
        q = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query); q.update(urllib.parse.parse_qs(data))
        self.handle_rq(q)
    def handle_rq(self, q):
        r = q.get("r", [""])[0]
        log.write(json.dumps({k: (v[0] if k != "p" else "***") for k, v in q.items()}) + " UA=" + str(self.headers.get("User-Agent")) + "\n"); log.flush()
        if r == "login2":
            if q.get("u", [""])[0] != "tester" or (q.get("p", [""])[0] != "secret" and q.get("t", [""])[0] != "TOKEN123"):
                return self.reply(401, json.dumps({"Success": False, "Error": "Invalid user/password combination. Please try again.", "Code": "invalid_credentials"}))
            return self.reply(200, json.dumps({"Success": True, "User": "tester", "Token": "TOKEN123", "Score": 0, "SoftcoreScore": 40, "Messages": 0, "AvatarUrl": HOST + "/UserPic/tester.png"}))
        if r == "achievementsets":
            achs = [dict(a, Flags=3, Author="me", BadgeURL=f"{HOST}/Badge/{a['BadgeName']}.png", BadgeLockedURL=f"{HOST}/Badge/{a['BadgeName']}_lock.png", Created=1, Modified=1) for a in ACH]
            return self.reply(200, json.dumps({"Success": True, "GameId": 777, "Title": "SNES test game", "ConsoleId": 3,
                "ImageIconUrl": HOST + "/Images/054321.png", "RichPresenceGameId": 777, "RichPresencePatch": RICH,
                "Sets": [{"AchievementSetId": 900, "GameId": 777, "Title": None, "Type": "core", "ImageIconUrl": HOST + "/Images/054321.png", "Achievements": achs, "Leaderboards": LBOARDS}]}))
        if r == "startsession":
            return self.reply(200, json.dumps({"Success": True, "Unlocks": [{"ID": i, "When": 1} for i in sorted(unlocked)], "HardcoreUnlocks": [], "ServerNow": int(time.time())}))
        if r in ("awardachievement", "submitlbentry") and os.path.exists(DOWN):
            return self.reply(503, "down")
        if r == "submitlbentry":
            sc = int(q["s"][0])
            return self.reply(200, json.dumps({"Success": True, "Response": {"Score": sc, "BestScore": sc, "RankInfo": {"Rank": 3, "NumEntries": 41},
                "TopEntries": [{"User": "tester", "Rank": 3, "Score": sc}]}}))
        if r == "awardachievement":
            unlocked.add(int(q["a"][0]))
            return self.reply(200, json.dumps({"Success": True, "Score": 0, "SoftcoreScore": 50, "AchievementID": int(q["a"][0]), "AchievementsRemaining": len(ACH) - len(unlocked)}))
        if r == "ping":
            return self.reply(200, json.dumps({"Success": True}))
        return self.reply(200, json.dumps({"Success": False, "Error": "unknown request " + r}))
ThreadingHTTPServer(("127.0.0.1", 8099), H).serve_forever()
