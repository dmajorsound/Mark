#!/bin/sh
# Minimal LGPL FFmpeg for MARK: picture reference (common editorial codecs) + Dolby E decoding.
# usage: ffmpeg_configure.sh <ffmpeg source dir> <install prefix> [extra configure args]
SRC="$1"; PREFIX="$2"; shift 2
"$SRC/configure" --prefix="$PREFIX" \
  --enable-static --disable-shared --enable-pic \
  --disable-programs --disable-doc --disable-network --disable-autodetect \
  --disable-everything --disable-avdevice --disable-avfilter --disable-postproc \
  --enable-avformat --enable-avcodec --enable-swscale --enable-swresample \
  --enable-protocol=file \
  --enable-demuxer=mov,mxf,avi,matroska,mpegts,mpegps,m4v,h264,hevc,mjpeg,s337m,wav,dv \
  --enable-decoder=dolby_e,h264,hevc,prores,dnxhd,mpeg2video,mpeg4,mjpeg,dvvideo,rawvideo,v210,v410,vp9,png,qtrle,pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le,pcm_s16be,pcm_s24be,aac,mp3 \
  --enable-parser=h264,hevc,mpegvideo,mpeg4video,mjpeg,dnxhd,vp9,png \
  --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb \
  "$@"
