lib_LTLIBRARIES = \
libalias.la \
libcomm.la 

libalias_la_LIBADD = \
../iomanager/libiomanager.la \
../interpret/libinterpret.la \
../descriptor/libdescriptor.la \
../output/liboutput.la \
../system/libsystem.la \
../help/libhelp.la \
../command/libcommand.la \
-ljsoncpp

libalias_la_SOURCES = alias.cpp

libcomm_la_SOURCES = \
areas.cpp \
bugs.cpp \
configs.cpp \
configweb.cpp \
chatweb.cpp \
corder.cpp \
impl.cpp \
run.cpp \
showtable.cpp \
who.cpp \
profileservlet.cpp \
writing.cpp \
communication.cpp \
description.cpp \
senses.cpp \
affects.cpp \
groupchannel.cpp \
following.cpp \
help.cpp \
helpcategory.cpp \
helpworldindex.cpp \
score.cpp \
title.cpp \
pcname.cpp \
prompt.cpp \
where.cpp \
demand.cpp \
wimpy.cpp \
account.cpp \
auction.cpp \
quit.cpp \
scan.cpp \
bodyposition.cpp \
move.cpp \
use.cpp \
magicitems.cpp \
give.cpp \
put.cpp \
search.cpp \
get.cpp \
exits.cpp \
look.cpp \
read.cpp \
examine.cpp \
inventory.cpp \
equipment.cpp \
open.cpp \
close.cpp \
lock.cpp \
unlock.cpp \
wizard.cpp \
set.cpp \
vault.cpp \
webblob.cpp \
webscript.cpp \
webtriggers.cpp \
webzonequests.cpp \
webaliases.cpp \
webmacros.cpp \
execservlet.cpp \
sandboxservlet.cpp \
accountservlet.cpp

libcomm_la_MOC = \
configs.h \
corder.h \
run.h \
writing.h \
groupchannel.h \
pcname.h

include $(top_srcdir)/src/Makefile.inc
include $(top_srcdir)/plug-ins/Makefile.inc

plugin_INCLUDES = \
-I$(top_srcdir)/plug-ins/communication \
$(INCLUDES_FIGHT) \
$(INCLUDES_SRC) \
-I$(top_srcdir)/plug-ins/traverse \
-I$(top_srcdir)/plug-ins/ed \
-I$(top_srcdir)/plug-ins/servlets \
-I$(top_srcdir)/plug-ins/ed/lib \
-I/usr/include/jsoncpp

libcomm_la_LIBADD = \
$(LIBADD_FIGHT) \
../traverse/libtraverse.la \
../ed/lib/libed.la \
../ed/libcoreed.la \
../servlets/libservlets.la \
../liquid/libliquid.la \
../communication/libcommunication.la \
-ljsoncpp

AM_CPPFLAGS += $(plugin_INCLUDES)
