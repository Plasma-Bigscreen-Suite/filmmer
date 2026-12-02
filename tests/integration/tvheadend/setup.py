#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 shreyasajj
#
# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
"""Starts a TVHeadend for Flimmer's integration tests and fills it with test data.

The server asks for a login (user "flimmer", password "flimmer-test", digest like a
default TVHeadend) and has channels with live test pictures and a guide. Once it is
ready it writes "ready" to the log and keeps serving."""
import json
import os
import socket
import subprocess
import sys
import time
import urllib.parse
import urllib.request
from datetime import datetime, timezone

CONFIG = "/tvh-config"
BASE = "http://127.0.0.1:9981/api/"
USER, PASSWORD = "flimmer", "flimmer-test"

# name, number, enabled, test picture
CHANNELS = [
    ("Test One", 1, True, "testsrc"),
    ("Test Two", 2, True, "smptebars"),
    ("Test Off", 3, False, "rgbtestsrc"),
    ("Test Zero", 0, True, "testsrc2"),
]
# A show every four minutes: more events than fit in one page of Flimmer's guide requests.
SHOW = 240


def api(path, **form):
    data = urllib.parse.urlencode(
        {k: v if isinstance(v, str) else json.dumps(v) for k, v in form.items()}).encode()
    with urllib.request.urlopen(BASE + path, data, timeout=30) as reply:
        body = reply.read()

        return json.loads(body) if body else {}


def wait(what, check, seconds=120):
    end = time.time() + seconds

    while time.time() < end:
        try:
            result = check()

            if result:
                return result
        except OSError:
            pass
        time.sleep(0.5)
    sys.exit("TVHeadend setup: no " + what)


def stream(picture, number):
    # TVHeadend splits a pipe:// address at spaces.
    return ("pipe:///usr/bin/ffmpeg -loglevel fatal -re -f lavfi -i %s=size=320x180:rate=25"
            " -f lavfi -i sine=frequency=440 -c:v mpeg2video -b:v 400k -c:a mp2"
            " -f mpegts -mpegts_service_id %d pipe:1" % (picture, number + 100))


def xmltv():
    now = int(time.time()) // SHOW * SHOW
    lines = ['<?xml version="1.0" encoding="UTF-8"?>', "<tv>"]

    def at(t):
        return datetime.fromtimestamp(t, timezone.utc).strftime("%Y%m%d%H%M%S +0000")

    for name, _, _, _ in CHANNELS:
        cid = name.replace(" ", ".").lower()
        lines.append('<channel id="%s"><display-name>%s</display-name></channel>' % (cid, name))

        for i in range(-12, 2 * 24 * 3600 // SHOW):
            start = now + i * SHOW
            lines.append('<programme start="%s" stop="%s" channel="%s"><title>%s show %d</title>'
                         "<desc>A show for testing.</desc></programme>"
                         % (at(start), at(start + SHOW), cid, name, i))
    lines.append("</tv>")

    return "\n".join(lines).encode()


def send_guide(path):
    with socket.socket(socket.AF_UNIX) as sock:
        sock.connect(path)
        sock.sendall(xmltv())


def main():
    os.makedirs(CONFIG, exist_ok=True)
    subprocess.run(["chown", "-R", "abc:abc", CONFIG], check=True)
    # -C: until the test user exists, anyone may set the server up.
    tvh = subprocess.Popen(["s6-setuidgid", "abc", "/usr/bin/tvheadend", "-C", "-c", CONFIG,
                            "--nosatipcli"])
    wait("server", lambda: api("serverinfo"))

    network = api("mpegts/network/create", **{"class": "iptv_network"},
                  conf={"networkname": "Test", "max_streams": 0, "skipinitscan": False})["uuid"]

    for name, number, enabled, picture in CHANNELS:
        api("mpegts/network/mux_create", uuid=network,
            conf={"iptv_url": stream(picture, number), "iptv_muxname": name, "iptv_sname": name,
                  "scan_state": 1})

    def services():
        entries = api("mpegts/service/grid", limit=100)["entries"]

        return entries if len(entries) == len(CHANNELS) else None

    for service in wait("services", services):
        name, number, enabled, _ = next(c for c in CHANNELS if c[0] == service["multiplex"])
        api("channel/create", conf={"name": name, "number": number, "enabled": enabled,
                                    "services": [service["uuid"]]})

    grabbers = api("epggrab/module/list")["entries"]
    external = next(g["uuid"] for g in grabbers if g["title"] == "External: XMLTV")
    api("idnode/save", node={"uuid": external, "enabled": True})
    sock_path = os.path.join(CONFIG, "epggrab", "xmltv.sock")
    wait("guide socket", lambda: os.path.exists(sock_path))
    send_guide(sock_path)

    # TVHeadend keeps only the shows of guide channels that belong to a channel.
    def guide_channels():
        entries = api("epggrab/channel/grid", limit=100)["entries"]

        return entries if len(entries) == len(CHANNELS) else None

    channels = {c["name"]: c["uuid"] for c in api("channel/grid", all=1, limit=100)["entries"]}

    for entry in wait("guide channels", guide_channels):
        api("idnode/save", node={"uuid": entry["uuid"], "channels": [channels[entry["name"]]]})

    send_guide(sock_path)

    def guide():
        return api("epg/events/grid", limit=1)["totalCount"] >= len(CHANNELS) * 100

    wait("guide", guide)

    # Recordings go to the config directory, which the server can write to.
    for dvr in api("dvr/config/grid")["entries"]:
        api("idnode/save", node={"uuid": dvr["uuid"], "storage": os.path.join(CONFIG, "recordings")})

    anyone = api("access/entry/grid")["entries"]
    api("access/entry/create", conf={"enabled": True, "username": USER, "prefix": "0.0.0.0/0,::/0",
                                     "streaming": ["basic", "advanced", "htsp"],
                                     "dvr": ["basic", "htsp", "all", "all_rw", "failed"],
                                     "webui": True, "admin": True})
    api("passwd/entry/create", conf={"enabled": True, "username": USER, "password": PASSWORD})
    api("idnode/delete", uuid=[entry["uuid"] for entry in anyone])

    print("ready", flush=True)
    sys.exit(tvh.wait())


main()
