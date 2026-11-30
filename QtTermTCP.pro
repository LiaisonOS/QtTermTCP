
QT += core gui
QT += network
QT += widgets
QT += serialport
QT += sql


TARGET = QtTermTCP
TEMPLATE = app

# The following define makes your compiler emit warnings if you use
# any feature of Qt which as been marked as deprecated (the exact warnings
# depend on your compiler). Please consult the documentation of the
# deprecated API in order to know how to port your code away from it.

DEFINES += QT_DEPRECATED_WARNINGS

# You can also make your code fail to compile if you use deprecated APIs.
# In order to do so, uncomment the following line.
# You can also select to disable deprecated APIs only up to a certain version of Qt.
DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x050000    # disables all the APIs deprecated before Qt 6.0.0


SOURCES += main.cpp\
        QtTermTCP.cpp\
        TermTCPCommon.cpp\
        TabDialog.cpp  \
        AGWCode.cpp \
        ax25.c \
        UZ7HOUtils.c \
        ax25_l2.c\
        utf8Routines.cpp \
        BBSCache.cpp \
        BBSCacheDialog.cpp \
        BBSDirectory.cpp \
        BBSDirectoryDialog.cpp \
        BBSStationEditor.cpp \
        Bulletin.cpp \
        BulletinComposer.cpp \
        BulletinOutboxDialog.cpp \
        BulletinSender.cpp \
        BulletinLiveSender.cpp \
        NodeHelpDialog.cpp \
        Bbs2Window.cpp \
        Node2Window.cpp \
        N2Views.cpp

HEADERS  += QtTermTCP.h\
        TabDialog.h \
        BBSCache.h \
        BBSCacheDialog.h \
        BBSDirectory.h \
        BBSDirectoryDialog.h \
        BBSStationEditor.h \
        Bulletin.h \
        BulletinComposer.h \
        BulletinOutboxDialog.h \
        BulletinSender.h \
        BulletinLiveSender.h \
        NodeHelpDialog.h \
        Bbs2Window.h \
        Node2Window.h \
        N2Views.h

FORMS    += QtTermTCP.ui\
        ListenPort.ui \
        AGWParams.ui \
        VARAConfig.ui \
        KISSConfig.ui \
        ColourConfig.ui \
        AGWConnect.ui \
        MERCURYConfig.ui 

RESOURCES += QtTermTCP.qrc

RC_ICONS = QtTermTCP.ico

QMAKE_LFLAGS += -no-pie
