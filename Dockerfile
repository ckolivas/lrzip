FROM alpine as builder

# Build a fixed release rather than whatever master holds at build time;
# override with --build-arg LRZIP_REF=<tag or branch>.
ARG LRZIP_REF=v0.7.4

RUN apk add --update git autoconf automake libtool gcc musl-dev zlib-dev bzip2-dev lzo-dev coreutils make g++ lz4-dev && \
    git clone --depth 1 --branch "${LRZIP_REF}" https://github.com/ckolivas/lrzip.git && \
    cd /lrzip && ./autogen.sh && ./configure && make -j `nproc` && make install

FROM alpine

RUN apk add --update --no-cache lzo libbz2 libstdc++ lz4-libs && \
    rm -rf /tmp/* /var/tmp/*

COPY --from=builder /usr/local/bin/lrzip /usr/local/bin/lrzip

CMD ["/bin/sh"]