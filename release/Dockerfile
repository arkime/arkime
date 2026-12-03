# Use Debian 13 slim as the base image
FROM debian:13-slim

ENV DEBIAN_FRONTEND=noninteractive

LABEL org.opencontainers.image.source="https://github.com/arkime/arkime"
LABEL org.opencontainers.image.description="Arkime, see https://arkime.com/docker for suggested tags"

# Neither build.yml nor release.yml configures a layer cache, so every layer is rebuilt
# each time. Keep it that way unless both layers below are reworked: a cached OS layer
# would skip the upgrade, and snapshot builds always pass the same ARKIME_TAG/ARKIME_BUILD
# (last-commitN/main), so a cached Arkime layer would never download the new deb.

# OS tools layer. The upgrade picks up Debian security fixes released since the
# debian:13-slim image was published. ca-certificates is only a Recommends of curl,
# so it must be listed when recommends are skipped.
RUN sed -i "s/main$/main contrib/g" /etc/apt/sources.list.d/debian.sources && \
    apt-get update && \
    apt-get upgrade -y --no-install-recommends && \
    apt-get install -y --no-install-recommends ca-certificates curl procps iproute2 geoipupdate tshark && \
    apt-get clean && \
    rm -rf /var/lib/apt/lists/*

# Arkime layer. ARGs are declared here so changing them only invalidates this layer.
# Both are required, there are no defaults, so a build never silently installs an
# older release. The build and release workflows always pass both.
# apt-get update is repeated because the OS layer removed the package lists, and the
# deb's dependencies come from the Debian repos.
# Recommends are kept for this install: libwww-perl only recommends
# liblwp-protocol-https-perl, which db.pl needs for https.
ARG ARKIME_TAG
ARG ARKIME_BUILD

RUN if [ -z "${ARKIME_TAG}" ] || [ -z "${ARKIME_BUILD}" ]; then \
      echo "Pass --build-arg ARKIME_TAG=... --build-arg ARKIME_BUILD=..., e.g. ARKIME_TAG=v6.9.2 ARKIME_BUILD=6.9.2-1"; \
      exit 1; \
    fi && \
    arch=$(arch | sed s/aarch64/arm64/ | sed s/x86_64/amd64/) && \
    echo "tag: ${ARKIME_TAG} build: ${ARKIME_BUILD} arch:${arch}" && \
    apt-get update && \
    curl -sSfLO https://github.com/arkime/arkime/releases/download/${ARKIME_TAG}/arkime_${ARKIME_BUILD}.debian13_${arch}.deb && \
    apt-get install -y ./arkime*.deb && \
    mv /opt/arkime/etc /opt/arkime/samples && \
    mkdir /opt/arkime/etc && \
    rm arkime*.deb && \
    apt-get clean && \
    rm -rf /var/lib/apt/lists/*

COPY release/docker.sh /opt/arkime/bin/docker.sh

# Define entrypoint or command, e.g., starting Arkime or a shell
CMD ["/bin/bash"]
