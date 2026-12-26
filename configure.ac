AC_INIT([arkime],[7.0.0-rc4-GIT])
AM_INIT_AUTOMAKE([-Wall -Werror foreign])
AC_PROG_CC
AC_PROG_CXX
AC_CHECK_TOOL([GIT],[git],[:])
AC_CONFIG_HEADERS([capture/arkimeconfig.h])
AC_PREFIX_DEFAULT(["/opt/arkime"])
AC_CHECK_HEADERS([sys/inotify.h])
AC_CONFIG_FILES([
  Makefile
  capture/Makefile
  capture/plugins/Makefile
  capture/plugins/daq/Makefile
  capture/plugins/pfring/Makefile
  capture/plugins/snf/Makefile
  capture/plugins/napatech/Makefile
  capture/plugins/lua/Makefile
  capture/plugins/kafka/Makefile
  capture/plugins/zeeklog/Makefile
  capture/plugins/mongodb/Makefile
  capture/plugins/mysqldb/Makefile
  arkstore/Makefile
  capture/parsers/Makefile
  capture/detections/Makefile
  db/Makefile
  tests/plugins/Makefile
  viewer/Makefile
  common/version.js
  parliament/Makefile
  release/Makefile
  release/afterinstall.sh
  wiseService/Makefile
  cont3xt/Makefile
])

AC_CHECK_LIB(uuid, main,,AC_MSG_ERROR(please install uuid library))
AC_CHECK_LIB(rt, main,,)
AC_CHECK_LIB(net, main,,)

AC_CHECK_LIB(dl, main,DL_LIB=-ldl,)
AC_SUBST(DL_LIB)
AC_CHECK_LIB(resolv, main,RESOLV_LIB=-lresolv,)
AC_SUBST(RESOLV_LIB)


AC_ARG_WITH([cont3xt],
    AS_HELP_STRING([--without-cont3xt], [Build without cont3xt]),
    [],
    [with_cont3xt=yes])
AM_CONDITIONAL([BUILD_CONT3XT], [test "x$with_cont3xt" != "xno"])

AC_ARG_WITH([wise],
    AS_HELP_STRING([--without-wise], [Build without wise]),
    [],
    [with_wise=yes])
AM_CONDITIONAL([BUILD_WISE], [test "x$with_wise" != "xno"])

AC_ARG_WITH([release],
    AS_HELP_STRING([--without-release], [Build without release]),
    [],
    [with_release=yes])
AM_CONDITIONAL([BUILD_RELEASE], [test "x$with_release" != "xno"])

AC_ARG_WITH([parliament],
    AS_HELP_STRING([--without-parliament], [Build without parliament]),
    [],
    [with_parliament=yes])
AM_CONDITIONAL([BUILD_PARLIAMENT], [test "x$with_parliament" != "xno"])


dnl OS Stuff
AC_CANONICAL_HOST
case $host_os in
darwin*)
  SHARED_FLAGS="--shared -undefined dynamic_lookup"
  UNDEFINED_FLAGS="-u _g_checksum_update -u _g_hmac_update -ljansson"
  ;;
*)
  SHARED_FLAGS="--shared"
  UNDEFINED_FLAGS="-u g_checksum_update -u g_hmac_update -u g_uri_unescape_segment -u nghttp2_hd_inflate_hd2"
esac
AC_SUBST(SHARED_FLAGS)
AC_SUBST(UNDEFINED_FLAGS)

dnl Checks for pfring
AC_MSG_CHECKING(for pfring)
AC_ARG_WITH(pfring,
[  --with-pfring=DIR use pfring build directory],
[ case "$withval" in
  no)
     AC_MSG_RESULT(no)
     ;;
  *)

  if test "x$withval" = xyes; then
    withval=/usr/local
  fi

  AC_MSG_RESULT($withval)
    if test -f $withval/userland/libpcap/pcap.h -a -f $withval/userland/libpcap/libpcap.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi

      PCAP_CFLAGS="-I$withval/userland/libpcap"
      PCAP_LIBS="$withval/userland/libpcap/libpcap.a $withval/userland/lib/libpfring.a -lnuma"
    elif test -f $withval/userland/libpcap/include/pcap.h -a -f $withval/userland/libpcap/lib/libpcap.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi

      PCAP_CFLAGS="-I$withval/userland/libpcap/include"
      PCAP_LIBS="$withval/userland/libpcap/lib/libpcap.a $withval/userland/lib/libpfring.a -lnuma"
    elif test -f $withval/pfring/include/pcap.h -a -f $withval/pfring/lib/libpcap.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi

      PCAP_CFLAGS="-I$withval/pfring/include"
      PCAP_LIBS="$withval/pfring/lib/libpcap.a $withval/pfring/lib/libpfring.a -lnuma"
    else
      AC_MSG_ERROR(pcap.h or libpcap.a not found in $withval)
    fi
    ;;
esac ], [
AC_MSG_RESULT(no) ])

dnl Checks for libpcap
AC_MSG_CHECKING(for libpcap)
AC_ARG_WITH(libpcap,
[  --with-libpcap=DIR use libpcap build directory],
[ case "$withval" in
  yes|no)
     AC_MSG_RESULT(no)
     ;;
  *)
  AC_MSG_RESULT($withval)
    if test -f $withval/pcap.h -a -f $withval/libpcap.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi

      PCAP_CFLAGS="-I$withval"
      PCAP_LIBS="$withval/libpcap.a "
      if test -x $withval/pcap-config; then
	 PCAP_LIBS+=`$withval/pcap-config --static --additional-libs`;
      fi
    elif test -f $withval/include/pcap.h -a -f $withval/lib/libpcap.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi

      PCAP_CFLAGS="-I$withval/include"
      PCAP_LIBS="$withval/lib/libpcap.a "
      if test -x $withval/pcap-config; then
	 PCAP_LIBS+=`$withval/pcap-config --static --additional-libs`;
      fi
    else
      AC_MSG_ERROR(pcap.h or libpcap.a not found in $withval)
    fi
    ;;
esac ], [
  if test "x$PCAP_LIBS" != "x"; then
      BLAHBLAH=1
  elif test -f ${prefix}/include/pcap.h; then
     PCAP_CFLAGS="-I${prefix}/include"
     PCAP_LIBS="-L${exec_prefix}/lib -lpcap"
  elif test -f /usr/include/pcap/pcap.h; then
     PCAP_CFLAGS="-I/usr/include/pcap"
     PCAP_LIBS="-lpcap"
  else
    TMP=$LIBS
    LIBS="-lpcap $LIBS"
    AC_LINK_IFELSE([AC_LANG_PROGRAM([[#include <pcap.h>]], [[pcap_open_offline("","")]])],[LIBPCAP_FOUND=1],[LIBPCAP_FOUND=0])
    LIBS=$TMP
    if test $LIBPCAP_FOUND = 1 ; then
      PCAP_LIBS="-lpcap"
    else
      AC_MSG_ERROR(libpcap not found)
    fi
  fi
AC_MSG_RESULT(yes) ])

# Do we have libnl?
# Modified version of what's in libpcap configure.ac.  Thank you libpcap!
#
AC_ARG_WITH(libnl,
AS_HELP_STRING([--without-libnl],[disable libnl support @<:@default=yes, on Linux, if present@:>@]),
        with_libnl=$withval,,)

if test x$with_libnl != xno ; then
        have_any_nl="no"

        #
        # Try libnl 3.x first.
        #
        AC_CHECK_LIB(nl-3, nl_socket_alloc,
        [
                #
                # Yes, we have libnl 3.x.
                #
                PCAP_LIBS="$PCAP_LIBS -lnl-genl-3 -lnl-3"
                have_any_nl="yes"
        ])

        if test x$have_any_nl = xno ; then
                #
                # Try libnl 2.x
                #
                AC_CHECK_LIB(nl, nl_socket_alloc,
                [
                        #
                        # Yes, we have libnl 2.x.
                        #
                        PCAP_LIBS="$PCAP_LIBS -lnl-genl -lnl"
                        have_any_nl="yes"
                ])
        fi

        if test x$have_any_nl = xno ; then
                #
                # No, we don't; do we have libnl 1.x?
                #
                AC_CHECK_LIB(nl, nl_handle_alloc,
                [
                        #
                        # Yes.
                        #
                        PCAP_LIBS="$PCAP_LIBS -lnl"
                        have_any_nl="yes"
                ])
        fi

        if test x$have_any_nl = xno ; then
                #
                # No, we don't have libnl at all.
                #
                if test x$with_libnl = xyes ; then
                        AC_MSG_ERROR([libnl support requested but libnl not found])
                fi
        fi
fi


AC_SUBST(PCAP_CFLAGS)
AC_SUBST(PCAP_LIBS)

dnl Checks for yara
AC_MSG_CHECKING(for yara)
AC_ARG_WITH(yara,
[  --with-yara=DIR use yara build directory],
[ case "$withval" in
  yes|no)
     AC_MSG_RESULT(no)
     ;;
  *)
  AC_MSG_RESULT($withval)
    if test -f $withval/libyara/yara.h -a -f $withval/libyara/.libs/libyara.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      YARA_CFLAGS="-I$withval/libyara"
      YARA_LIBS="$withval/libyara/.libs/libyara.a"
    elif test -f $withval/libyara/include/yara.h -a -f $withval/libyara/.libs/libyara.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      YARA_CFLAGS="-I$withval/libyara/include"
      YARA_LIBS="$withval/libyara/.libs/libyara.a"
    elif test -f $withval/libyara/include/yara.h -a -f $withval/.libs/libyara.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      YARA_CFLAGS="-I$withval/libyara/include"
      YARA_LIBS="$withval/.libs/libyara.a"
    elif test -f $withval/include/yara.h -a -f $withval/lib/libyara.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      YARA_CFLAGS="-I$withval/include"
      YARA_LIBS="$withval/lib/libyara.a"
    else
      AC_MSG_ERROR(yara.h or libyara.a not found in $withval)
    fi
    ;;
esac ], [
  if test -f ${prefix}/include/libyara/yara.h; then
     YARA_CFLAGS="-I${prefix}/include/libyara"
     YARA_LIBS="-L${exec_prefix}/lib -lyara"
  elif test -f /usr/include/libyara/yara.h; then
     YARA_CFLAGS=""
     YARA_LIBS="-lyara"
  else
    TMP=$LIBS
    LIBS="-lyara $LIBS"
    AC_LINK_IFELSE([AC_LANG_PROGRAM([[#include <yara.h>]], [[yr_initialize()]])],[LIBYARA_FOUND=1],[LIBYARA_FOUND=0])
    LIBS=$TMP
    if test $LIBYARA_FOUND = 1 ; then
      YARA_LIBS="-lyara"
    else
      AC_MSG_ERROR(yara not found)
    fi
  fi
AC_MSG_RESULT(yes) ])
AC_SUBST(YARA_CFLAGS)
AC_SUBST(YARA_LIBS)


dnl Checks for maxminddb
AC_MSG_CHECKING(for maxminddb)
AC_ARG_WITH(maxminddb,
[  --with-maxminddb=DIR use maxminddb build directory],
[ case "$withval" in
  yes|no)
     AC_MSG_RESULT(no)
     ;;
  *)
  AC_MSG_RESULT($withval)
    if test -f $withval/include/maxminddb.h -a -f $withval/src/.libs/libmaxminddb.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      MAXMINDDB_CFLAGS="-I$withval/include"
      MAXMINDDB_LIBS="$withval/src/.libs/libmaxminddb.a"
    elif test -f $withval/include/maxminddb.h -a -f $withval/lib/libmaxminddb.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      MAXMINDDB_CFLAGS="-I$withval/include"
      MAXMINDDB_LIBS="$withval/lib/libmaxminddb.a"
    else
      AC_MSG_ERROR(maxminddb.h or libmaxminddb.a not found in $withval)
    fi
    ;;
esac ], [
  if test -f ${prefix}/include/maxminddb.h; then
     MAXMINDDB_CFLAGS="-I${prefix}/include"
     MAXMINDDB_LIBS="-L${exec_prefix}/lib -lmaxminddb"
  elif test -f /usr/include/maxminddb.h; then
     MAXMINDDB_CFLAGS=""
     MAXMINDDB_LIBS="-lmaxminddb"
  else
    TMP=$LIBS
    LIBS="-lmaxminddb $LIBS"
    AC_LINK_IFELSE([AC_LANG_PROGRAM([[#include <maxminddb.h>]], [[MMDB_open(NULL, MMDB_MODE_MMAP, NULL)]])],[LIBMAXMINDDB_FOUND=1],[LIBMAXMINDDB_FOUND=0])
    LIBS=$TMP
    if test $LIBMAXMINDDB_FOUND = 1 ; then
      MAXMINDDB_LIBS="-lmaxminddb"
    else
      AC_MSG_ERROR(maxminddb not found)
    fi
  fi
AC_MSG_RESULT(yes) ])
AC_SUBST(MAXMINDDB_CFLAGS)
AC_SUBST(MAXMINDDB_LIBS)


dnl Checks for glib2, these are wrong
AC_MSG_CHECKING(for glib2)
AC_ARG_WITH(glib2,
[  --with-glib2=DIR use glib2 build directory],
[ case "$withval" in
  yes|no)
     AC_MSG_RESULT(no)
     ;;
  *)
  AC_MSG_RESULT($withval)
    if test -f $withval/glib/glib.h -a -f $withval/glib/.libs/libglib-2.0.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      GLIB2_CFLAGS="-I$withval/glib -I$withval -I$withval/gmodule -I$withval/gobject"
      GLIB2_LIBS="$withval/glib/.libs/libglib-2.0.a $withval/gio/.libs/libgio-2.0.a $withval/gobject/.libs/libgobject-2.0.a $withval/gthread/.libs/libgthread-2.0.a $withval/gmodule/.libs/libgmodule-2.0.a $withval/glib/.libs/libglib-2.0.a"
    elif test -f $withval/glib/glib.h -a -f $withval/_build/glib/libglib-2.0.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      GLIB2_CFLAGS="-I$withval/glib -I$withval -I$withval/gmodule -I$withval/gobject -I$withval/_build/glib -I$withval/_build"
      GLIB2_LIBS="$withval/_build/glib/libglib-2.0.a $withval/_build/gio/libgio-2.0.a $withval/_build/gobject/libgobject-2.0.a $withval/_build/gthread/libgthread-2.0.a $withval/_build/gmodule/libgmodule-2.0.a $withval/_build/glib/libglib-2.0.a"
    else
      AC_MSG_ERROR(glib.h or libglib-2.0.a not found in $withval)
    fi
    ;;
esac ], [
  GLIB2_CFLAGS=`pkg-config gio-2.0 gobject-2.0 gthread-2.0 glib-2.0 gmodule-2.0 --cflags`
  GLIB2_LIBS=`pkg-config gio-2.0 gobject-2.0 gthread-2.0 glib-2.0 gmodule-2.0 --libs`
AC_MSG_RESULT(yes) ])
AC_SUBST(GLIB2_CFLAGS)
AC_SUBST(GLIB2_LIBS)

dnl Checks for curl
AC_MSG_CHECKING(for curl)
AC_ARG_WITH(curl,
[  --with-curl=DIR use curl build directory],
[ case "$withval" in
  yes)
    AC_CHECK_LIB(curl, main,,AC_MSG_ERROR(please install curl library))
     ;;
  no)
     AC_MSG_RESULT(no)
     ;;
  *)
  AC_MSG_RESULT($withval)
    if test -f $withval/include/curl/curl.h -a -f $withval/lib/.libs/libcurl.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      CURL_CFLAGS="-I$withval/include"
      CURL_LIBS="$withval/lib/.libs/libcurl.a"
    elif test -f $withval/include/curl/curl.h -a -f $withval/lib/libcurl.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      CURL_CFLAGS="-I$withval/include"
      CURL_LIBS="$withval/lib/libcurl.a"
    else
      AC_MSG_ERROR(curl.h or libcurl.a not found in $withval)
    fi
    ;;
esac ], [
  CURL_CFLAGS=`pkg-config libcurl --cflags`
  CURL_LIBS=`pkg-config libcurl --libs`
AC_MSG_RESULT(yes) ])
AC_SUBST(CURL_CFLAGS)
AC_SUBST(CURL_LIBS)

dnl Checks for lua
AC_MSG_CHECKING(for lua)
AC_ARG_WITH(lua,
[  --with-lua=DIR use lua build directory],
[ case "$withval" in
  yes)
    AC_CHECK_LIB(lua, main,,AC_MSG_ERROR(please install lua library))
     ;;
  no)
     AC_MSG_RESULT(no)
     ;;
  *)
  AC_MSG_RESULT($withval)
    if test -f $withval/src/lauxlib.h -a -f $withval/src/lua.h; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      LUA_CFLAGS="-I$withval/src"
      LUA_LIBS="$withval/src/liblua.a"
    else
      AC_MSG_ERROR(lua.h or liblua.a not found in $withval)
    fi
    ;;
esac ], [
  if test -z "$LUA_LIBS"; then
    for lua_pc in lua lua5.4 lua-5.4 lua5.3 lua-5.3; do
      if pkg-config --exists "$lua_pc >= 5.3" 2>/dev/null; then
        LUA_CFLAGS=`pkg-config $lua_pc --cflags`
        LUA_LIBS=`pkg-config $lua_pc --libs`
        break
      fi
    done
    test -z "$LUA_LIBS" && LUA_LIBS=-llua
  fi
AC_MSG_RESULT(yes) ])
AC_SUBST(LUA_CFLAGS)
AC_SUBST(LUA_LIBS)

dnl easybutton uses --with-lua=no with LUA_CFLAGS/LUA_LIBS set, so what links decides if the lua plugin is built
AC_MSG_CHECKING(whether to build the lua plugin)
save_CFLAGS="$CFLAGS"
save_LIBS="$LIBS"
CFLAGS="$CFLAGS $LUA_CFLAGS"
LIBS="$LUA_LIBS $LIBS $DL_LIB -lm"
AC_LINK_IFELSE([AC_LANG_PROGRAM([[
#include <lua.h>
#include <lauxlib.h>
]], [[lua_State *L = luaL_newstate(); return lua_isinteger(L, 1);]])],
  [BUILD_LUA=yes], [BUILD_LUA=no])
CFLAGS="$save_CFLAGS"
LIBS="$save_LIBS"
AC_MSG_RESULT($BUILD_LUA)
AC_SUBST(BUILD_LUA)

dnl Checks for libfile/magic
AC_MSG_CHECKING(for magic)
AC_ARG_WITH(magic,
[  --with-magic=DIR use magic build directory],
[ case "$withval" in
  yes)
    AC_CHECK_LIB(magic, main,MAGIC_LIBS=-lmagic,AC_MSG_ERROR(please install magic library))
     ;;
  no)
     AC_MSG_RESULT(no)
     ;;
  *)
  AC_MSG_RESULT($withval)
    if test -f $withval/src/magic.h -a -f $withval/src/.libs/libmagic.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      MAGIC_CFLAGS="-I$withval/src"
      MAGIC_LIBS="$withval/src/.libs/libmagic.a"
    else
      AC_MSG_ERROR(magic.h or libmagic.a not found in $withval)
    fi
    ;;
esac ], [
  AC_CHECK_LIB(magic,main,MAGIC_LIBS=-lmagic,AC_MSG_ERROR(please install magic library))
AC_MSG_RESULT(yes) ])
AC_SUBST(MAGIC_CFLAGS)
AC_SUBST(MAGIC_LIBS)

dnl Checks for nghttp2
AC_MSG_CHECKING(for nghttp2)
AC_ARG_WITH(nghttp2,
[  --with-nghttp2=DIR use nghttp2 build directory],
[ case "$withval" in
  yes)
    AC_CHECK_LIB(nghttp2,main,NGHTTP2_LIBS=-lnghttp2,AC_MSG_ERROR(please install nghttp2 library))
     ;;
  no)
     AC_MSG_RESULT(no)
     ;;
  *)
  AC_MSG_RESULT($withval)
    if test -f $withval/lib/includes/nghttp2/nghttp2.h -a -f $withval/lib/.libs/libnghttp2.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      NGHTTP2_CFLAGS="-I$withval/lib/includes"
      NGHTTP2_LIBS="$withval/lib/.libs/libnghttp2.a"
    else
      AC_MSG_ERROR(nghttp2.h or libnghttp2.a not found in $withval)
    fi
    ;;
esac ], [
  AC_CHECK_LIB(nghttp2, main,NGHTTP2_LIBS=-lnghttp2,AC_MSG_ERROR(please install nghttp2 library))
AC_MSG_RESULT(yes) ])
AC_SUBST(NGHTTP2_CFLAGS)
AC_SUBST(NGHTTP2_LIBS)


dnl Checks for zstd
AC_MSG_CHECKING(for zstd)
AC_ARG_WITH(zstd,
[  --with-zstd=DIR use zstd build directory],
[ case "$withval" in
  yes)
     AC_CHECK_LIB(zstd, main, AC_DEFINE([HAVE_ZSTD], [1], [Define if libzstd is available]) ZSTD_LIBS=-lzstd, AC_MSG_ERROR(please install zstd library))
     ;;
  no)
     AC_MSG_RESULT(no)
     ;;
  *)
    AC_MSG_RESULT($withval)
    UNDEFINED_FLAGS+=" -u ZSTD_decompress"
    if test -f $withval/lib/zstd.h -a -f $withval/lib/libzstd.a; then
      owd=`pwd`
      if cd $withval; then
        withval=`pwd`;
        cd $owd;
      fi
      ZSTD_CFLAGS="-I$withval/lib"
      ZSTD_LIBS="$withval/lib/libzstd.a"
      AC_DEFINE([HAVE_ZSTD], [1], [Define if libzstd is available])
    else
      AC_MSG_ERROR(zstd.h or libzstd.a not found in $withval)
    fi
    ;;
esac ], [
  AC_DEFINE([HAVE_ZSTD], [1], [Define if libzstd is available])
  ZSTD_CFLAGS=`pkg-config libzstd --cflags`
  ZSTD_LIBS=`pkg-config libzstd --libs`
AC_MSG_RESULT(yes) ])
AC_SUBST(ZSTD_CFLAGS)
AC_SUBST(ZSTD_LIBS)

dnl Checks for kafka
AC_MSG_CHECKING(for kafka)
AC_ARG_WITH(kafka,
[  --with-kafka=DIR use kafka (librdkafka) build directory],
[ case "$withval" in
  no)
     AC_MSG_RESULT(no)
     ;;
  *)

  if test "x$withval" = xyes; then
    withval=/usr/local/include/librdkafka/
  fi

  AC_MSG_RESULT($withval)
    if test -f $withval/src/rdkafka.h -a -f $withval/src/librdkafka.a; then
      KAFKA_CFLAGS="-I$withval/src"
      KAFKA_LIBS=$withval/src/librdkafka.a
    elif test -f $withval/rdkafka.h; then
      KAFKA_CFLAGS="-I$withval"
      KAFKA_LIBS="-lrdkafka"
    else
      AC_MSG_ERROR(rdkafka.h or librdkafka.a not found in $withval)
    fi
    ;;
esac ], [
  KAFKA_CFLAGS=
  KAFKA_LIBS=
AC_MSG_RESULT(no) ])
AC_SUBST(KAFKA_CFLAGS)
AC_SUBST(KAFKA_LIBS)

dnl python
AC_ARG_WITH([python],
    AS_HELP_STRING([--with-python], [Enable Python support (default: auto)]),
    [with_python=$withval],
    [with_python=auto])

AS_IF([test "x$with_python" != "xno"], [
    PKG_CHECK_MODULES([PYTHON], [python-3.13-embed], [
        AC_DEFINE([HAVE_PYTHON], [1], [Define to 1 if Python 3.13+ embed is available via pkg-config.])
        have_python=yes
        AC_MSG_NOTICE([Found Python 3.13 embed via pkg-config.])
    ], [
        PKG_CHECK_MODULES([PYTHON], [python-3.12-embed], [
            AC_DEFINE([HAVE_PYTHON], [1], [Define to 1 if Python 3.12+ embed is available via pkg-config.])
            have_python=yes
            AC_MSG_NOTICE([Found Python 3.12 embed via pkg-config.])
        ], [
            PKG_CHECK_MODULES([PYTHON], [python3-embed >= 3.12], [
                AC_DEFINE([HAVE_PYTHON], [1], [Define to 1 if generic Python 3.12+ embed is available via pkg-config.])
                have_python=yes
                AC_MSG_NOTICE([Found generic Python 3.12+ embed via pkg-config.])
            ], [
                AS_IF([test "x$with_python" = "xyes"], [
                    AC_MSG_ERROR([Python 3.12 or newer with embedding support is required but not found via pkg-config.])
                ], [
                    AC_MSG_WARN([Python 3.12 or newer with embedding support not found via pkg-config, Python support disabled.])
                ])
                have_python=no
            ])
        ])
    ])
], [
    have_python=no
])

AC_SUBST([PYTHON_CFLAGS])
AC_SUBST([PYTHON_LIBS])

dnl Checks for libxdp, used by the afxdp reader. Optional, linux only.
AC_ARG_WITH([libxdp],
  AS_HELP_STRING([--with-libxdp], [Build the AF_XDP reader (requires libxdp)]))

have_libxdp=no
AS_IF([test "x$with_libxdp" != "xno"], [
    PKG_CHECK_MODULES([LIBXDP], [libxdp >= 1.2.0], [
        AC_DEFINE([HAVE_LIBXDP], [1], [Define to 1 if libxdp is available for the afxdp reader.])
        dnl libxdp has no version macro or runtime call, pkg-config is the only source
        LIBXDP_VERSION=`$PKG_CONFIG --modversion libxdp`
        AC_DEFINE_UNQUOTED([LIBXDP_VERSION], ["$LIBXDP_VERSION"], [Version of libxdp capture was built against.])
        have_libxdp=yes
        AC_MSG_NOTICE([Found libxdp $LIBXDP_VERSION, afxdp reader enabled.])
    ], [
        AS_IF([test "x$with_libxdp" = "xyes"], [
            AC_MSG_ERROR([libxdp was requested but not found via pkg-config. Install libxdp-dev.])
        ], [
            AC_MSG_WARN([libxdp not found via pkg-config, afxdp reader disabled.])
        ])
    ])
])

AC_SUBST([LIBXDP_CFLAGS])
AC_SUBST([LIBXDP_LIBS])

dnl Checks for libpq, lets capture write its cluster db metadata to Postgres. Optional.
AC_ARG_WITH([libpq],
  AS_HELP_STRING([--with-libpq], [Write capture metadata to a Postgres dbUrl (requires libpq 13 or newer)]))

have_libpq=no
AS_IF([test "x$with_libpq" != "xno"], [
    PKG_CHECK_MODULES([LIBPQ], [libpq >= 13], [
        AC_DEFINE([HAVE_LIBPQ], [1], [Define to 1 if libpq is available for a Postgres dbUrl.])
        have_libpq=yes
        LIBPQ_VERSION=`$PKG_CONFIG --modversion libpq`
        AC_MSG_NOTICE([Found libpq $LIBPQ_VERSION, Postgres dbUrl enabled.])
    ], [
        AS_IF([test "x$with_libpq" = "xyes"], [
            AC_MSG_ERROR([libpq 13 or newer was requested but not found via pkg-config. Install libpq-dev or libpq-devel.])
        ], [
            AC_MSG_WARN([libpq 13 or newer not found via pkg-config, Postgres dbUrl disabled.])
        ])
    ])
])

AC_SUBST([LIBPQ_CFLAGS])
AC_SUBST([LIBPQ_LIBS])

dnl Checks for SQLite. arkstore needs 3.22 or newer; capture writing its cluster db metadata to a SQLite dbUrl needs
dnl 3.35 or newer (RETURNING), EL9 has 3.34.
AC_ARG_WITH([sqlite],
  AS_HELP_STRING([--with-sqlite], [Write capture metadata to a SQLite dbUrl (requires SQLite 3.35 or newer)]))

have_sqlite=no
AS_IF([test "x$with_sqlite" != "xno"], [
    PKG_CHECK_MODULES([SQLITE], [sqlite3 >= 3.22], [
        SQLITE_VERSION=`$PKG_CONFIG --modversion sqlite3`
        AS_IF([$PKG_CONFIG --atleast-version=3.35 sqlite3], [
            AC_DEFINE([HAVE_SQLITE], [1], [Define to 1 if SQLite is available for a SQLite dbUrl.])
            have_sqlite=yes
            AC_MSG_NOTICE([Found SQLite $SQLITE_VERSION, SQLite dbUrl enabled.])
        ], [
            AS_IF([test "x$with_sqlite" = "xyes"], [
                AC_MSG_ERROR([SQLite 3.35 or newer was requested, found $SQLITE_VERSION.])
            ], [
                AC_MSG_WARN([SQLite $SQLITE_VERSION is older than 3.35, capture's SQLite dbUrl disabled, arkstore still builds.])
            ])
        ])
    ], [
        AS_IF([test "x$with_sqlite" = "xyes"], [
            AC_MSG_ERROR([SQLite 3.35 or newer was requested but not found via pkg-config. Install libsqlite3-dev or sqlite-devel.])
        ], [
            AC_MSG_WARN([SQLite 3.22 or newer not found via pkg-config, SQLite dbUrl disabled and arkstore won't build.])
        ])
    ])
])

AC_SUBST([SQLITE_CFLAGS])
AC_SUBST([SQLITE_LIBS])

dnl jemalloc
AC_ARG_WITH(jemalloc,
  AS_HELP_STRING([--with-jemalloc], [Use jemalloc memory allocator]))

dnl tcmalloc
AC_ARG_WITH(tcmalloc,
  AS_HELP_STRING([--with-tcmalloc], [Use tcmalloc memory allocator]))

if test "x$with_jemalloc" = "xyes" -a "x$with_tcmalloc" = "xyes"; then
  AC_MSG_ERROR([Cannot use both --with-jemalloc and --with-tcmalloc])
fi

JEMALLOC_LIBS=""
if test "x$with_jemalloc" = "xyes"; then
  AC_CHECK_LIB(jemalloc, malloc,
    [JEMALLOC_LIBS="-ljemalloc"],
    [AC_MSG_ERROR([jemalloc requested but not found. Install libjemalloc-dev.])])
fi
AC_SUBST(JEMALLOC_LIBS)

TCMALLOC_LIBS=""
if test "x$with_tcmalloc" = "xyes"; then
  AC_CHECK_LIB(tcmalloc_minimal, malloc,
    [TCMALLOC_LIBS="-ltcmalloc_minimal"],
    [AC_CHECK_LIB(tcmalloc, malloc,
      [TCMALLOC_LIBS="-ltcmalloc"],
      [AC_MSG_ERROR([tcmalloc requested but not found. Install libgoogle-perftools-dev.])])])
fi
AC_SUBST(TCMALLOC_LIBS)

AS_IF([test "$prefix" = "NONE"],
    [AC_DEFINE_UNQUOTED(CONFIG_PREFIX,"$ac_default_prefix", [config prefix directory])],
    [AC_DEFINE_UNQUOTED(CONFIG_PREFIX,"$prefix", [config prefix directory])])

AC_OUTPUT
