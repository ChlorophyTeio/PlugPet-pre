#ifndef PANDAGL_INCLUDE_CONFIG_H
#define PANDAGL_INCLUDE_CONFIG_H

#define PANDAGL_VERSION "0.1.0-a"
#define PANDAGL_VERSION_MAJOR 0
#define PANDAGL_VERSION_MINOR 1
#define PANDAGL_VERSION_ALTER 0
#define PANDAGL_STATIC_BUILD 1
#define PANDAGL_HAS_TEXT 1
#define PANDAGL_HAS_FONT 1
#define PANDAGL_HAS_IMAGE 1

/*
 * freetype 由 third_party/freetype 提供（静态库）。
 * fontconfig / libpng / libjpeg 当前未启用，图片解码仅支持 BMP。
 */
#define PANDAGL_HAS_FREETYPE 1
/* #undef PANDAGL_HAS_FONTCONFIG */
/* #undef PANDAGL_HAS_LIBPNG */
/* #undef PANDAGL_HAS_LIBJPEG */

#endif
