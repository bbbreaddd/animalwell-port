FROM debian:13-slim

COPY tools/install-dependencies.sh /tmp/install-dependencies.sh
RUN sh /tmp/install-dependencies.sh \
    && rm -rf /var/lib/apt/lists/* /tmp/install-dependencies.sh

WORKDIR /workspace
ENV HOME=/tmp AW_BUILD_ROOT=/workspace/build/docker
ENTRYPOINT ["/workspace/build.sh"]
