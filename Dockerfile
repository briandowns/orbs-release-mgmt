FROM debian:bookworm-slim

RUN apt update && apt upgrade -y && \
    apt install -y \
        ca-certificates \
        build-essential \
        git \
        libcurl4-openssl-dev \
        libjansson-dev \
        libgit2-dev \
        libyaml-dev && \
        rm -rf /var/lib/apt/lists/*

WORKDIR /app

RUN git clone --depth 1 https://github.com/briandowns/librattler && \
    cd librattler && \
    make && make install && \
    ldconfig
RUN git clone --depth 1 https://github.com/briandowns/libgithub && \
    cd libgithub && \
    make && make install && \
    ldconfig

COPY . /app

RUN make

CMD ["bin/orbs-release-mgmt"]
