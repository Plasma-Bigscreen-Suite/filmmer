# SPDX-FileCopyrightText: 2026 shreyasajj
#
# SPDX-License-Identifier: BSD-2-Clause

# A TVHeadend with a login, test channels and a guide for Flimmer's integration
# tests. A fixed release, so the tests don't change with TVHeadend's.
#
#   docker build -t flimmer-tvheadend tests/integration/tvheadend
#   docker run --rm -p 9981:9981 flimmer-tvheadend
#
# The server is set up once it logs "ready".
FROM lscr.io/linuxserver/tvheadend:8837853a-ls288

COPY setup.py /setup.py

EXPOSE 9981
ENTRYPOINT ["python3", "/setup.py"]
