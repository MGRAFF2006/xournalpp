# Tools for build-deps.sh and the core. Sources and results stay in mounted folders.
FROM emscripten/emsdk:7.0.5
RUN apt-get update && apt-get install -y --no-install-recommends \
        gperf gettext libglib2.0-dev-bin ninja-build patch pkg-config python3-packaging python3-pip xz-utils \
    && pip3 install --break-system-packages 'meson==1.13.1' \
    && rm -rf /var/lib/apt/lists/*
