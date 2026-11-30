#!/usr/bin/env bash
# Author : Sylvain Deguire (VA2OPS)
# Purpose: Node 2.0 window logic test - the real Node2Window fed simulated
#          LinBPQ traffic, run offscreen. Exit 0 = all checks pass.
set -e
cd "$(dirname "$0")/.."
OUT=/tmp/node2-harness; mkdir -p "$OUT"
QT="-I/usr/include/x86_64-linux-gnu/qt5 -I/usr/include/x86_64-linux-gnu/qt5/QtWidgets -I/usr/include/x86_64-linux-gnu/qt5/QtGui -I/usr/include/x86_64-linux-gnu/qt5/QtCore -I/usr/include/x86_64-linux-gnu/qt5/QtSql"
for h in Node2Window Bbs2Window BBSCache BulletinComposer BulletinOutboxDialog N2Views; do /usr/lib/qt5/bin/moc $h.h -o "$OUT/moc_$h.cpp"; done
g++ -std=c++17 -fPIC $QT -I. test/node2_harness.cpp Node2Window.cpp Bbs2Window.cpp BBSCache.cpp BulletinComposer.cpp BulletinOutboxDialog.cpp Bulletin.cpp N2Views.cpp "$OUT/moc_N2Views.cpp" "$OUT/moc_BulletinOutboxDialog.cpp" \
    "$OUT/moc_Node2Window.cpp" "$OUT/moc_Bbs2Window.cpp" "$OUT/moc_BBSCache.cpp" "$OUT/moc_BulletinComposer.cpp" \
    -lQt5Widgets -lQt5Gui -lQt5Sql -lQt5Core -o "$OUT/harness"
HOME="$OUT/home" QT_QPA_PLATFORM=offscreen "$OUT/harness"
