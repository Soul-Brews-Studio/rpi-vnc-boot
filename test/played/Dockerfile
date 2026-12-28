# The tool box, and the libraries of the viewer for this computer in place of those for the Pi: the checkers for memory and for threads do
# not run under the emulator of a processor
ARG TOOLS
FROM $TOOLS
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends libvncserver-dev libxkbcommon-dev libdrm-dev zlib1g-dev \
 && rm -rf /var/lib/apt/lists/*
