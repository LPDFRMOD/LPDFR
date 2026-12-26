#!/usr/bin/env python3
"""LPDFR's player counter: how many games are running the mod right now.

A game sends POST /ping every couple of minutes with a random number it made up when it started. A number not heard
from for GONE seconds stops counting. Everything is kept in memory: nothing is written to disk, nothing is logged,
and after a restart the count is right again as soon as every game has pinged once.

  POST /ping    body: 32 hex digits    {"now": 12, "next": 120}   next: seconds until this game should ping again
  GET  /count                          {"now": 12}                for the website
  GET  /badge                          for the README's badge (shields.io's "endpoint" format)
  GET  /you                            the address this program sees you at, to check the web server in front of it

Listens on 127.0.0.1 only: a web server in front of it does HTTPS and passes the visitor's address in X-Real-IP.
Needs Python 3.8 or newer and nothing else. Settings, from the environment: PORT (8787), EVERY (120).
"""
import ipaddress
import json
import os
import re
import threading
import time
from collections import OrderedDict
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = int(os.environ.get("PORT", "8787"))
EVERY = int(os.environ.get("EVERY", "120"))  # seconds between two pings of a game
GONE = EVERY * 5 // 2  # one lost ping doesn't drop a game from the count
PER_ADDRESS = 6  # games counted from one address, so that nobody can fake a crowd from home


class Players:
    def __init__(self):
        self.lock = threading.Lock()
        self.games = OrderedDict()  # number: (when it stops counting, address), the first to go first
        self.homes = {}  # address: games counted there

    def _forget(self, game):
        address = self.games.pop(game)[1]
        self.homes[address] -= 1
        if not self.homes[address]:
            del self.homes[address]

    def _now(self):
        now = time.monotonic()
        while self.games:
            game, (until, _) = next(iter(self.games.items()))
            if until > now:
                break
            self._forget(game)
        return len(self.games)

    def ping(self, game, address):
        with self.lock:
            self._now()
            if game in self.games:
                self._forget(game)
            if self.homes.get(address, 0) < PER_ADDRESS:
                self.games[game] = (time.monotonic() + GONE, address)
                self.homes[address] = self.homes.get(address, 0) + 1
            return len(self.games)

    def count(self):
        with self.lock:
            return self._now()


players = Players()


class Handler(BaseHTTPRequestHandler):
    server_version = "lpdfr-count"
    sys_version = ""
    timeout = 10  # seconds a connection may take

    def address(self):
        given = self.headers.get("X-Real-IP", "").strip() or self.client_address[0]
        try:
            ip = ipaddress.ip_address(given)
        except ValueError:
            return "unknown"
        if ip.version == 6 and ip.ipv4_mapped:
            ip = ip.ipv4_mapped
        if ip.version == 6:  # a home has a whole /64 of these
            return str(ipaddress.ip_network((ip, 64), strict=False))
        return str(ip)

    def answer(self, status, data, keep="no-store"):
        body = json.dumps(data).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", keep)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/count":
            self.answer(200, {"now": players.count()}, "public, max-age=15")
        elif path == "/badge":
            now = players.count()
            self.answer(200, {"schemaVersion": 1, "label": "playing now", "message": str(now),
                              "color": "brightgreen" if now else "lightgrey", "cacheSeconds": 300}, "public, max-age=60")
        elif path == "/you":
            self.answer(200, {"you": self.address()})
        else:
            self.answer(404, {"error": "not found"})

    do_HEAD = do_GET

    def do_POST(self):
        if self.path.split("?")[0] != "/ping":
            return self.answer(404, {"error": "not found"})
        if self.headers.get("Origin"):  # a web page, not the game
            return self.answer(403, {"error": "games only"})
        size = self.headers.get("Content-Length", "")
        game = self.rfile.read(min(int(size), 1024)).decode("latin-1") if re.fullmatch("[0-9]{1,9}", size) else ""
        if not re.fullmatch("[0-9a-f]{32}", game):
            return self.answer(400, {"error": "32 hex digits, please"})
        self.answer(200, {"now": players.ping(game, self.address()), "next": EVERY})

    def log_message(self, *_):
        pass


class Server(ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 256


if __name__ == "__main__":
    print("counting on 127.0.0.1:%d, a ping every %d s, gone after %d s" % (PORT, EVERY, GONE), flush=True)
    Server(("127.0.0.1", PORT), Handler).serve_forever()
