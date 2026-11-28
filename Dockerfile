# Warriors of Fate 32xM build environment.  See README.md: ./build.sh /path/to/wof.zip
# The cross compilers come prebuilt in the toolchain image (docker/toolchain.Dockerfile); build.sh / build.ps1 pass
# TOOLCHAIN, pulling the published image or building it locally.
ARG TOOLCHAIN=ghcr.io/ihamana/wof32x-toolchain:gcc13.5-1
FROM ${TOOLCHAIN}
# Source Han Serif TC (variable OTF, release 2.003R; SIL OFL 1.1): the Chinese glyphs
RUN mkdir -p /opt/fonts && wget -q -O /opt/fonts/SourceHanSerifTC-VF.otf \
        https://github.com/adobe-fonts/source-han-serif/raw/2.003R/Variable/OTF/SourceHanSerifTC-VF.otf && \
    (echo "8b71377f002adbe22387a780b0a09b5e263e9404196df5411c0ff5d682dd2703  /opt/fonts/SourceHanSerifTC-VF.otf" | sha256sum -c - || \
     echo "WARNING: Source Han Serif file differs from the one the release used: some Chinese glyphs may differ")
RUN pip install --no-cache-dir numpy==2.5.3 scipy==1.18.1 pillow==12.3.0 openpyxl==3.1.5
ENV PATH=/opt/tc/bin:$PATH
WORKDIR /wof
ENTRYPOINT ["/wof/scripts/build_all.sh"]
CMD ["/rom/wof.zip", "/wof/out"]
