/*
 * Bbs2Window.cpp
 *
 * Author : Sylvain Deguire (VA2OPS)
 */

#include "Bbs2Window.h"
#include "Node2Window.h"
#include "BBSCache.h"
#include "NodeHelpDialog.h"   // liveActiveNode()
#include "BulletinComposer.h"
#include "BulletinOutboxDialog.h"
#include "BulletinLiveSender.h"   // liveBulletinSend()

#include <QVBoxLayout>
#include <climits>
#include <QKeySequence>
#include <QShortcut>
#include <QTextCursor>
#include <QFrame>
#include <QMenu>
#include <QMessageBox>
#include <QGridLayout>
#include <QRegularExpression>
#include <QHBoxLayout>
#include <QComboBox>
#include <QSpinBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QLabel>
#include <QSplitter>
#include <QInputDialog>
#include <QLineEdit>
#include <QFontDatabase>
#include <QStringList>
#include <QColor>
#include <QBrush>
#include <QCheckBox>
#include <QSettings>

QString GetConfPath();


Bbs2Window::Bbs2Window(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("LiaisonOS — BBS 2.0");
    setWindowFlags(windowFlags() | Qt::WindowMinMaxButtonsHint);   // maximize / minimize
    setMinimumSize(820, 600);

    QVBoxLayout *main = new QVBoxLayout(this);

    // --- control bar (menu-style, no command line) ---------------------
    QHBoxLayout *bar = new QHBoxLayout();
    m_bar = bar;
    m_nodeTitle = new QLabel("Node");
    bar->addWidget(m_nodeTitle);
    m_nodeCombo = new QComboBox();
    m_nodeCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    bar->addWidget(m_nodeCombo);

    bar->addSpacing(16);
    bar->addWidget(new QLabel("Latest"));
    m_latestSpin = new QSpinBox();
    m_latestSpin->setRange(1, 999);
    m_latestSpin->setValue(25);
    bar->addWidget(m_latestSpin);
    m_latestBtn = new QPushButton("Load");
    m_latestBtn->setToolTip("Load the latest messages (LL n).");
    bar->addWidget(m_latestBtn);

    m_mineBtn = new QPushButton("My mail");
    m_mineBtn->setToolTip("Your messages (LM).");
    bar->addWidget(m_mineBtn);

    m_rangeBtn = new QPushButton("Range…");
    m_rangeBtn->setToolTip("Messages by number (L a-b).");
    bar->addWidget(m_rangeBtn);

    m_listBtn = new QPushButton("List…");
    m_listBtn->setToolTip("List the messages to (L>), from (L<) or at (L@) a callsign.");
    QMenu *listMenu = new QMenu(m_listBtn);
    listMenu->addAction("To a callsign… (L>)",   this, [this] { loadFiltered('>'); });
    listMenu->addAction("From a callsign… (L<)", this, [this] { loadFiltered('<'); });
    listMenu->addAction("At a BBS… (L@)",        this, [this] { loadFiltered('@'); });
    m_listBtn->setMenu(listMenu);
    bar->addWidget(m_listBtn);

    m_filesBtn = new QPushButton("Files…");
    m_filesBtn->setToolTip("The BBS's files (FILES): pick one to read it (READ <name>).");
    bar->addWidget(m_filesBtn);
    connect(m_filesBtn, &QPushButton::clicked, this, &Bbs2Window::showFiles);

    bar->addSpacing(12);
    bar->addWidget(new QLabel("Layout"));
    m_layout = new QComboBox();
    m_layout->addItem("Horizontal", false);    // list on top, message underneath
    m_layout->addItem("Vertical", true);       // list on the left, message on the right
    m_layout->setToolTip("Horizontal: the list above the message (narrow screens).\n"
                         "Vertical: the list on the left, the message on the right.");
    bar->addWidget(m_layout);

    bar->addStretch();
    // No terminal (default ON): the list/read exchanges this window sends do
    // not scroll through the terminal; they are still parsed and cached.
    m_noTerm = new QCheckBox("No terminal");
    m_noTerm->setToolTip("Keep this window's BBS commands and their replies out of "
                         "the terminal.\nUncheck to see the raw exchange there.");
    m_noTerm->setChecked(QSettings(GetConfPath(), QSettings::IniFormat)
                             .value("BBS2/NoTerminal", true).toBool());
    connect(m_noTerm, &QCheckBox::toggled, this, [](bool on) {
        QSettings(GetConfPath(), QSettings::IniFormat).setValue("BBS2/NoTerminal", on);
    });
    bar->addWidget(m_noTerm);
    main->addLayout(bar);

    // --- list over reading pane ----------------------------------------
    QSplitter *split = new QSplitter(Qt::Vertical);
    m_split = split;

    m_table = new QTableWidget(0, 7);
    QStringList headers;
    headers << "#" << "Date" << "Type" << "To / @" << "From" << "Subject" << "Size";
    m_table->setHorizontalHeaderLabels(headers);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->setVisible(false);
    // #, Date, Type, To, From fit their content; Subject always fills the
    // rest of the width (a long subject is elided, never a sideways scroll).
    for (int c = 0; c < 5; ++c)
        m_table->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    // Size in bytes, at the right like a mail client: what it costs on HF.
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    m_table->horizontalHeaderItem(6)->setToolTip("Size in bytes - what the message costs to read on the air.");
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    split->addWidget(m_table);

    // Reading pane, like a mail viewer: the header (subject + From/To/Date)
    // stays put, only the body scrolls.
    QWidget *readPane = new QWidget();
    QVBoxLayout *rl = new QVBoxLayout(readPane);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(0);
    m_hdr = new QFrame();
    m_hdr->setObjectName("bbsHdr");
    m_hdr->setStyleSheet("QFrame#bbsHdr { border-bottom: 2px solid #FFA500; }");
    // Mail layout: From/To/Type on the left, Date and Bid on the right,
    // the subject across the bottom.
    QGridLayout *hl = new QGridLayout(m_hdr);
    hl->setContentsMargins(8, 6, 8, 6);
    hl->setHorizontalSpacing(16);
    hl->setVerticalSpacing(4);
    m_hdrTitle = new QLabel();
    m_hdrTitle->setWordWrap(true);
    m_hdrTitle->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont tf = m_hdrTitle->font();
    tf.setBold(true);
    tf.setPointSizeF(tf.pointSizeF() * 1.25 * 0.9);   // header 10% smaller
    m_hdrTitle->setFont(tf);
    m_hdrFields = new QLabel();
    m_hdrFields->setTextFormat(Qt::RichText);
    m_hdrFields->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_hdrFields->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_hdrRight = new QLabel();
    m_hdrRight->setTextFormat(Qt::RichText);
    m_hdrRight->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_hdrRight->setAlignment(Qt::AlignRight | Qt::AlignTop);
    QFont hf = m_hdrFields->font();
    hf.setPointSizeF(hf.pointSizeF() * 0.9);       // header 10% smaller
    m_hdrFields->setFont(hf);
    m_hdrRight->setFont(hf);
    hl->addWidget(m_hdrFields, 0, 0);
    hl->addWidget(m_hdrRight,  0, 1);
    hl->addWidget(m_hdrTitle,  1, 0, 1, 2);
    hl->setColumnStretch(0, 1);
    m_hdr->hide();
    rl->addWidget(m_hdr);
    m_read = new QPlainTextEdit();
    m_read->setReadOnly(true);
    m_read->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_read->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_read->setPlaceholderText("Double-click a message to read it.");
    rl->addWidget(m_read, 1);
    split->addWidget(readPane);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    {
        const bool vertical = QSettings(GetConfPath(), QSettings::IniFormat)
                                  .value("BBS2/LayoutVertical", false).toBool();
        m_layout->setCurrentIndex(vertical ? 1 : 0);
        applyLayout(vertical);
        connect(m_layout, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            const bool v = m_layout->currentData().toBool();
            QSettings(GetConfPath(), QSettings::IniFormat).setValue("BBS2/LayoutVertical", v);
            applyLayout(v);
        });
    }
    main->addWidget(split, /*stretch=*/1);

    // Bottom bar: status on the left, Compose / Reply on the right.
    QHBoxLayout *bottom = new QHBoxLayout();
    m_status = new QLabel();
    bottom->addWidget(m_status, 1);
    m_composeBtn = new QPushButton("Compose…");
    m_composeBtn->setToolTip("Write a new bulletin or message.");
    bottom->addWidget(m_composeBtn);
    m_replyBtn = new QPushButton("Reply…");
    m_replyBtn->setToolTip("Reply to the message on display (to its sender).");
    m_replyBtn->setEnabled(false);
    bottom->addWidget(m_replyBtn);
    m_clearOldBtn = new QPushButton("Clear all…");
    m_clearOldBtn->setToolTip("Nothing selected: remove this node's whole cache. A bulletin "
                              "selected: remove the ones older than it. The BBS itself is not touched.");
    bottom->addWidget(m_clearOldBtn);
    connect(m_clearOldBtn, &QPushButton::clicked, this, &Bbs2Window::clearOlder);
    m_outboxBtn = new QPushButton("Bulletins…");
    m_outboxBtn->setToolTip("Your bulletins: Pending, Sent, Failed (and the scheduled ones).");
    bottom->addWidget(m_outboxBtn);
    connect(m_outboxBtn, &QPushButton::clicked, this, [this] {
        if (!m_outboxDlg) {
            m_outboxDlg = new BulletinOutboxDialog(this);
            connect(m_outboxDlg, &QDialog::finished, this, [this] {
                m_outboxDlg->deleteLater();
                m_outboxDlg = nullptr;
            });
        }
        m_outboxDlg->show();
        m_outboxDlg->raise();
        m_outboxDlg->activateWindow();
    });
    main->addLayout(bottom);

    // Changing node (or opening) just re-shows the cache; the buttons fetch.
    connect(m_nodeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int){ refreshCurrent(); });
    connect(m_latestBtn, &QPushButton::clicked, this, &Bbs2Window::loadLatest);
    connect(m_mineBtn,   &QPushButton::clicked, this, &Bbs2Window::loadMine);
    connect(m_rangeBtn,  &QPushButton::clicked, this, &Bbs2Window::loadRange);
    connect(m_composeBtn, &QPushButton::clicked, this, &Bbs2Window::compose);
    connect(m_replyBtn,  &QPushButton::clicked, this, &Bbs2Window::reply);
    connect(m_table,     &QTableWidget::itemClicked,
            this, &Bbs2Window::onRowClicked);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        // A bulletin selected: clear the older ones. None: clear all of this node.
        m_clearOldBtn->setText(m_table->selectedItems().isEmpty() ? "Clear all…" : "Clear older…");
    });
    // Esc in the list: unselect (then the button clears the whole cache of the node).
    QShortcut *unsel = new QShortcut(QKeySequence(Qt::Key_Escape), m_table);
    unsel->setContext(Qt::WidgetWithChildrenShortcut);
    connect(unsel, &QShortcut::activated, this, [this] {
        m_table->clearSelection();
        m_table->setCurrentCell(-1, -1);
    });
    connect(m_table,     &QTableWidget::itemDoubleClicked,
            this, &Bbs2Window::onRowActivated);
    if (g_bbsCache) {
        connect(g_bbsCache, &BBSCache::messageStored,
                this, &Bbs2Window::onMessageStored);
        connect(g_bbsCache, &BBSCache::bulletinsUpdated,
                this, &Bbs2Window::onBulletinsUpdated);
        connect(g_bbsCache, &BBSCache::disconnected,
                this, &Bbs2Window::onDisconnected);
        // Reaching a BBS prompt re-enables the fetch commands. Old-style
        // connect (string-based): bbsDetected carries Ui_ListenSession*, which
        // is only forward-declared here, so the function-pointer form won't
        // compile. updateCommandState() ignores the signal's args.
        connect(g_bbsCache, SIGNAL(bbsDetected(Ui_ListenSession*, const QString&)),
                this, SLOT(updateCommandState()));
    }

    reloadNodes();
    refreshCurrent();       // show cache on open; don't auto-send a command
    updateCommandState();   // grey out fetch commands if no live link
}


QString Bbs2Window::currentNode() const
{
    if (m_embedded) {
        // Offline: the cache picked in the node list (this node's BBS first).
        if (m_pickShown && !m_nodeCombo->currentText().isEmpty()) return m_nodeCombo->currentText();
        const QString live = liveActiveNode();
        // In the BBS: its live name. Otherwise (at the node prompt): the
        // cache of this node's BBS from the last visit.
        if (!live.isEmpty() && !m_locked) return live;
        if (!m_offlineNode.isEmpty()) return m_offlineNode;
        if (!live.isEmpty()) return live;
    }
    return m_nodeCombo->currentText();
}

QString Bbs2Window::liveCacheNode() const
{
    return m_locked ? QString() : liveActiveNode();
}

void Bbs2Window::setOfflineNode(const QString &cacheNode)
{
    if (cacheNode == m_offlineNode) return;
    m_offlineNode = cacheNode;
    if (m_pickShown) {                      // offline: start the list on this node's cache
        const int i = m_nodeCombo->findText(cacheNode);
        if (i >= 0) m_nodeCombo->setCurrentIndex(i);   // refreshes the list
        return;
    }
    if (m_locked) refreshCurrent();
}


void Bbs2Window::reloadNodes()
{
    m_nodeCombo->blockSignals(true);
    m_nodeCombo->clear();
    if (g_bbsCache) {
        const QStringList nodes = g_bbsCache->getKnownNodes();
        for (const QString &n : nodes)
            m_nodeCombo->addItem(n);
    }
    QString active = liveActiveNode();
    if (!active.isEmpty()) {
        int idx = m_nodeCombo->findText(active);
        if (idx < 0) { m_nodeCombo->insertItem(0, active); idx = 0; }
        m_nodeCombo->setCurrentIndex(idx);
    }
    m_nodeCombo->blockSignals(false);
}


void Bbs2Window::populate(const QList<QVariantMap> &rows)
{
    m_table->setRowCount(0);
    for (const QVariantMap &b : rows) {
        int r = m_table->rowCount();
        m_table->insertRow(r);

        QString toAt = b.value("category").toString();
        QString dist = b.value("dist").toString();
        if (!dist.isEmpty())
            toAt += " @" + dist;

        QTableWidgetItem *idItem =
            new QTableWidgetItem(b.value("msg_id").toString());
        idItem->setData(Qt::UserRole, b.value("msg_id").toInt());

        m_table->setItem(r, 0, idItem);
        m_table->setItem(r, 1, new QTableWidgetItem(b.value("date").toString()));
        m_table->setItem(r, 2, new QTableWidgetItem(b.value("type").toString()));
        m_table->setItem(r, 3, new QTableWidgetItem(toAt));
        m_table->setItem(r, 4, new QTableWidgetItem(b.value("from_call").toString()));
        m_table->setItem(r, 5, new QTableWidgetItem(b.value("title").toString()));
        QTableWidgetItem *sizeItem = new QTableWidgetItem(b.value("size").toString());
        sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(r, 6, sizeItem);

        // Green = body already cached (single-click opens instantly), matching
        // the Bulletin Cache tool's convention.
        if (b.value("has_body").toInt() != 0) {
            QBrush green(QColor(0, 150, 0));
            for (int c = 0; c < m_table->columnCount(); ++c)
                if (QTableWidgetItem *it = m_table->item(r, c))
                    it->setForeground(green);
        }
    }
}


void Bbs2Window::refreshCurrent()
{
    QString node = currentNode();
    if (node.isEmpty() || !g_bbsCache) {
        populate({});
        m_status->setText("No node selected.");
        return;
    }
    QList<QVariantMap> all = g_bbsCache->getCachedBulletins(node);  // newest first
    QList<QVariantMap> rows;
    if (m_view == ViewLastList) {
        // My mail (LM): exactly what the BBS's last list reply contained.
        const QList<int> ids = g_bbsCache->lastListIds(node);
        for (int id : ids)
            for (const QVariantMap &b : all)
                if (b.value("msg_id").toInt() == id) { rows.append(b); break; }
        const QString what = m_lastListCmd == "LM" ? QStringLiteral("My mail (LM)") : m_lastListCmd;
        m_status->setText(ids.isEmpty() ? QString("%1: waiting for the BBS reply…").arg(what)
                          : QString("%1: %2 message%3 from %4.")
                                .arg(what).arg(rows.size()).arg(rows.size() == 1 ? "" : "s").arg(node));
    } else if (m_view == ViewFilter) {
        // L> / L< / L@ : what the cache knows for that callsign (base call, no SSID).
        const QString want = m_filterCall.section('-', 0, 0);
        for (const QVariantMap &b : all) {
            const QString field = (m_filterKind == '>') ? b.value("category").toString()
                                : (m_filterKind == '<') ? b.value("from_call").toString()
                                                        : b.value("dist").toString();
            const QString f = field.toUpper();
            const bool hit = (m_filterKind == '@')
                ? (f == want || f.startsWith(want + "."))      // VA2OPS or VA2OPS.#QC...
                : (f.section('-', 0, 0) == want);
            if (hit) rows.append(b);
        }
        const char *what = m_filterKind == '>' ? "to" : m_filterKind == '<' ? "from" : "at";
        m_status->setText(QString("Showing %1 cached %2 %3 for %4.")
                          .arg(rows.size()).arg(what, m_filterCall, node));
    } else if (m_view == ViewRange) {
        for (const QVariantMap &b : all) {
            int id = b.value("msg_id").toInt();
            if (id >= m_rangeLo && id <= m_rangeHi)
                rows.append(b);
        }
        m_status->setText(QString("Showing %1 cached in %2-%3 for %4.")
                          .arg(rows.size()).arg(m_rangeLo).arg(m_rangeHi).arg(node));
    } else {
        // Online: the latest N (what LL N asks for). Offline: the whole cache
        // of that node - nothing to fetch, everything known is worth seeing.
        rows = canSend() ? all.mid(0, m_latestSpin->value()) : all;
        int readable = 0;
        for (const QVariantMap &b : all) if (b.value("has_body").toInt() != 0) ++readable;
        QString span;
        if (!all.isEmpty())
            span = QString(" (%1 → %2)").arg(all.last().value("date").toString(), all.first().value("date").toString());
        m_status->setText(canSend()
            ? QString("Showing latest %1 of %2 cached for %3.").arg(rows.size()).arg(all.size()).arg(node)
            : QString("Offline — all %1 cached for %2%3; %4 in green can be read (click).")
                  .arg(all.size()).arg(node, span).arg(readable));
    }
    populate(rows);
}

void Bbs2Window::loadLatest()
{
    // Button: ask the BBS for the latest N (LL N) over the live session, and
    // show whatever's cached meanwhile. onBulletinsUpdated() refreshes the list
    // when the reply finishes arriving.
    m_view = ViewLatest;
    refreshCurrent();
    QString node = currentNode();
    if (node.isEmpty()) return;
    if (!canSend()) return;                 // offline: the cache, as shown
    int n = m_latestSpin->value();
    sendBbs(QString("LL %1").arg(n));
    m_status->setText(QString("Requested LL %1 from %2 — list fills in as the "
                              "reply arrives (you must be at the BBS prompt).")
                      .arg(n).arg(node));
}

void Bbs2Window::onBulletinsUpdated(const QString &node)
{
    if (node == currentNode())
        refreshCurrent();
}

void Bbs2Window::onDisconnected(const QString &node)
{
    Q_UNUSED(node);
    // If we were waiting on a double-click Read, the link dropped before the
    // body arrived — stop waiting and say so (the reconnect text is NOT the
    // message).
    if (m_pendingMsgId >= 0) {
        m_pendingMsgId = -1;
        showNotice("Disconnected from the BBS before the message "
                   "arrived — reconnect and try again.");
        m_status->setText("Disconnected.");
    }
    updateCommandState();   // grey out fetch commands now the link is gone
    if (m_view == ViewLastList) {           // "My mail" needs the BBS: back to the cache
        m_view = ViewLatest;
        refreshCurrent();
    }
}

void Bbs2Window::updateCommandState()
{
    // Embedded in Node 2.0: no node picker while connected (that connection's
    // node only); offline, any cached node can be browsed, as in the BBS Cache.
    if (m_embedded) {
        const bool offline = !liveSessionConnected();
        if (offline != m_pickShown) {
            m_pickShown = offline;
            m_nodeCombo->setVisible(offline);
            m_nodeTitle->setVisible(offline);
            if (offline) {
                reloadNodes();
                const int i = m_nodeCombo->findText(m_offlineNode);
                m_nodeCombo->blockSignals(true);
                if (i >= 0) m_nodeCombo->setCurrentIndex(i);
                m_nodeCombo->blockSignals(false);
                m_nodeCombo->setToolTip("Offline: browse the cache of any node visited before.");
            }
            refreshCurrent();
        }
    }
    // Browsing the cache (node select, single-click a green row) always works.
    // The commands that talk to the BBS (LL / LM / L a-b, and double-click
    // Read of an uncached message) only make sense on a live link.
    bool connected = canSend();
    m_latestBtn->setEnabled(true);          // offline: the latest cached
    m_mineBtn->setEnabled(connected);
    m_rangeBtn->setEnabled(true);           // offline: the cached ones in range
    m_listBtn->setEnabled(true);            // works on the cache too (offline)
    m_filesBtn->setEnabled(true);           // shows what was read, even offline
    if (m_filesRefresh) m_filesRefresh->setEnabled(connected);
    QString tip = connected ? QString()
        : m_locked ? m_lockWhy
        : QStringLiteral("Connect to a BBS to fetch — cache browsing works offline.");
    m_latestBtn->setToolTip(connected ? QStringLiteral("Load the latest messages (LL n).")
                                      : QStringLiteral("Offline: the latest cached — green ones open with a click."));
    m_mineBtn->setToolTip(connected ? QStringLiteral("Your messages (LM).") : tip);
    m_rangeBtn->setToolTip(connected ? QStringLiteral("Messages by number (L a-b).")
                                     : QStringLiteral("Offline: the cached ones in that range."));
}


void Bbs2Window::loadRange()
{
    QString node = currentNode();
    if (node.isEmpty() || !g_bbsCache) return;

    bool ok = false;
    QString text = QInputDialog::getText(this, "Range (L a-b)",
        "Message numbers, e.g. 16400-16424:", QLineEdit::Normal, "", &ok);
    if (!ok || text.trimmed().isEmpty()) return;

    QStringList parts = text.split('-', Qt::SkipEmptyParts);
    if (parts.size() != 2) { m_status->setText("Enter a range like 16400-16424."); return; }
    int lo = parts[0].trimmed().toInt();
    int hi = parts[1].trimmed().toInt();
    if (lo > hi) qSwap(lo, hi);

    m_view = ViewRange;
    m_rangeLo = lo;
    m_rangeHi = hi;
    refreshCurrent();                               // show cached in range now
    if (!canSend()) {
        m_status->setText("Not connected to a BBS — showing cache only.");
        return;
    }
    sendBbs(QString("L %1-%2").arg(lo).arg(hi));
    m_status->setText(QString("Requested L %1-%2 from %3 — list fills in as the "
                              "reply arrives.").arg(lo).arg(hi).arg(node));
}


void Bbs2Window::loadFiltered(char kind)
{
    QString node = currentNode();
    if (node.isEmpty() || !g_bbsCache) return;
    const char *what = kind == '>' ? "To" : kind == '<' ? "From" : "At";
    bool ok = false;
    const QString call = QInputDialog::getText(this, QString("List %1 (L%2)").arg(what).arg(kind),
        kind == '@' ? "BBS (e.g. VA2OPS, WW, USA):" : "Callsign:",
        QLineEdit::Normal, m_filterKind == kind ? m_filterCall : QString(), &ok).trimmed().toUpper();
    if (!ok || call.isEmpty()) return;
    if (call.contains(QRegularExpression("\\s"))) { m_status->setText("One callsign only."); return; }

    m_view = ViewFilter;
    m_filterKind = kind;
    m_filterCall = call;
    refreshCurrent();                               // show what is cached now
    if (!canSend()) {
        m_status->setText("Not connected to a BBS — showing cache only.");
        return;
    }
    sendBbs(QString("L%1 %2").arg(kind).arg(call));
    m_status->setText(QString("Requested L%1 %2 from %3 — list fills in as the reply arrives.")
                          .arg(kind).arg(call, node));
}

void Bbs2Window::followTypedCommand(const QString &typed)
{
    const QString cmd = typed.trimmed().toUpper();
    const QString node = currentNode();
    if (node.isEmpty()) return;

    static const QRegularExpression rxRead("^R\\s+(\\d+)$");
    const QRegularExpressionMatch r = rxRead.match(cmd);
    if (r.hasMatch()) {
        const int msgId = r.captured(1).toInt();
        for (int row = 0; row < m_table->rowCount(); ++row)        // select its row
            if (QTableWidgetItem *it = m_table->item(row, 0))
                if (it->data(Qt::UserRole).toInt() == msgId) m_table->setCurrentCell(row, 0);
        m_pendingNode  = node;                   // onMessageStored() shows it
        m_pendingMsgId = msgId;
        showNotice(QString("Reading message %1 from the BBS…").arg(msgId));
        m_status->setText(QString("R %1 — waiting for the BBS reply…").arg(msgId));
        return;
    }
    // FILES / READ <name> typed: the Files window shows the reply.
    if (cmd == "FILES" || cmd.startsWith("LISTF")) {
        showFiles(false);                            // the typed command asks already
        m_filesStatus->setText("Asking the BBS for its files…");
        return;
    }
    if (cmd.startsWith("READ ") || cmd.startsWith("READFILE ")) {
        showFiles(false);
        m_pendingFile = typed.trimmed().section(' ', 1).trimmed();
        m_fileView->setPlainText(QString("Reading %1 from the BBS…").arg(m_pendingFile));
        m_filesStatus->setText(QString("READ %1 — waiting for the BBS reply…").arg(m_pendingFile));
        return;
    }
    // A list command: show exactly what the BBS answers.
    static const QRegularExpression rxList("^L(L|M|B|T|P|>|<|@)?(\\s.*)?$");
    if (rxList.match(cmd).hasMatch() && g_bbsCache) {
        m_view = ViewLastList;
        m_lastListCmd = cmd;
        populate({});
        m_status->setText(QString("%1: waiting for the BBS reply…").arg(cmd));
    }
}

// ---- files (FILES / READ <name>) ---------------------------------------------

void Bbs2Window::showFiles(bool ask)
{
    if (!m_filesDlg) {
        m_filesDlg = new QDialog(this);
        m_filesDlg->setWindowTitle("LiaisonOS — BBS Files");
        m_filesDlg->setWindowFlags(m_filesDlg->windowFlags() | Qt::WindowMinMaxButtonsHint);
        m_filesDlg->resize(980, 600);
        QVBoxLayout *v = new QVBoxLayout(m_filesDlg);
        QHBoxLayout *top = new QHBoxLayout();
        m_filesRefresh = new QPushButton("Refresh (FILES)");
        m_filesRefresh->setToolTip("Ask the BBS for its file list again.");
        top->addWidget(m_filesRefresh);
        m_filesStatus = new QLabel();
        top->addWidget(m_filesStatus, 1);
        v->addLayout(top);

        QSplitter *sp = new QSplitter(Qt::Horizontal);
        m_filesTable = new QTableWidget(0, 2);
        m_filesTable->setHorizontalHeaderLabels({ "File", "Size" });
        m_filesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_filesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_filesTable->setSelectionMode(QAbstractItemView::SingleSelection);
        m_filesTable->verticalHeader()->setVisible(false);
        m_filesTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_filesTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_filesTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        sp->addWidget(m_filesTable);
        m_fileView = new QPlainTextEdit();
        m_fileView->setReadOnly(true);
        m_fileView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_fileView->setPlaceholderText("Click a file to read it (READ <name>).\n"
                                       "Double-click reads it again from the BBS.");
        sp->addWidget(m_fileView);
        sp->setSizes({ 380, 600 });
        v->addWidget(sp, 1);

        connect(m_filesRefresh, &QPushButton::clicked, this, [this] {
            if (!canSend()) return;
            m_filesStatus->setText("Asking the BBS for its files…");
            sendBbs("FILES");
        });
        connect(m_filesTable, &QTableWidget::itemClicked, this, [this](QTableWidgetItem *it) {
            if (QTableWidgetItem *n = m_filesTable->item(it->row(), 0)) openFile(n->text(), false);
        });
        connect(m_filesTable, &QTableWidget::itemDoubleClicked, this, [this](QTableWidgetItem *it) {
            if (QTableWidgetItem *n = m_filesTable->item(it->row(), 0)) openFile(n->text(), true);
        });
        if (g_bbsCache) {
            connect(g_bbsCache, &BBSCache::filesListed, this, [this](const QString &node) {
                if (node == currentNode()) fillFiles();
            });
            connect(g_bbsCache, &BBSCache::fileRead, this, [this](const QString &node, const QString &name) {
                if (node != currentNode() || name != m_pendingFile) return;
                m_pendingFile.clear();
                m_fileView->setPlainText(g_bbsCache->fileText(node, name));
                m_fileView->moveCursor(QTextCursor::Start);
                m_filesStatus->setText(QString("%1 (read from the BBS).").arg(name));
            });
        }
    }
    fillFiles();
    m_filesRefresh->setEnabled(canSend());
    // First time for this node: ask the BBS (only while in the BBS).
    if (ask && m_filesTable->rowCount() == 0 && canSend()) {
        m_filesStatus->setText("Asking the BBS for its files…");
        sendBbs("FILES");
    }
    m_filesDlg->show();
    m_filesDlg->raise();
    m_filesDlg->activateWindow();
}

void Bbs2Window::fillFiles()
{
    const QString node = currentNode();
    const auto list = g_bbsCache ? g_bbsCache->files(node) : QList<QPair<QString, qint64>>();
    m_filesTable->setRowCount(0);
    for (const auto &f : list) {
        const int r = m_filesTable->rowCount();
        m_filesTable->insertRow(r);
        m_filesTable->setItem(r, 0, new QTableWidgetItem(f.first));
        QTableWidgetItem *sz = new QTableWidgetItem(QString::number(f.second));
        sz->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_filesTable->setItem(r, 1, sz);
        if (g_bbsCache->hasFileText(node, f.first))            // read already: green
            for (int c = 0; c < 2; ++c) m_filesTable->item(r, c)->setForeground(QColor(0, 150, 0));
    }
    m_filesStatus->setText(list.isEmpty()
        ? (canSend() ? QString() : QStringLiteral("Not in the BBS — connect to list its files."))
        : QString("%1 file%2 on %3 — click one to read it.")
              .arg(list.size()).arg(list.size() == 1 ? "" : "s").arg(node));
}

void Bbs2Window::openFile(const QString &name, bool forceRead)
{
    const QString node = currentNode();
    if (!forceRead && g_bbsCache && g_bbsCache->hasFileText(node, name)) {
        m_fileView->setPlainText(g_bbsCache->fileText(node, name));
        m_fileView->moveCursor(QTextCursor::Start);
        m_filesStatus->setText(QString("%1 (already read — double-click to read it again).").arg(name));
        return;
    }
    if (!canSend()) {
        m_filesStatus->setText("Not in the BBS — connect to read the file.");
        return;
    }
    m_pendingFile = name;
    m_fileView->setPlainText(QString("Reading %1 from the BBS…").arg(name));
    m_filesStatus->setText(QString("READ %1 — waiting for the BBS reply…").arg(name));
    sendBbs("READ " + name);
}

void Bbs2Window::loadMine()
{
    // LM: the BBS lists the messages for the logged-in user. The cache keeps
    // the ids of that reply; the list shows exactly those when it ends.
    QString node = currentNode();
    if (node.isEmpty() || !g_bbsCache) return;
    if (!canSend()) {
        m_status->setText("Not connected to a BBS — My mail (LM) needs the BBS.");
        return;
    }
    m_view = ViewLastList;
    m_lastListCmd = "LM";
    populate({});
    sendBbs("LM");
    m_status->setText(QString("Requested LM from %1 — your messages fill in as the reply arrives.").arg(node));
}


void Bbs2Window::clearOlder()
{
    const QString node = currentNode();
    if (node.isEmpty() || !g_bbsCache) return;
    const int row = m_table->selectedItems().isEmpty() ? -1 : m_table->currentRow();
    QTableWidgetItem *idItem = row >= 0 ? m_table->item(row, 0) : nullptr;
    const bool all = (idItem == nullptr);              // nothing selected: the whole cache of the node
    const int msgId = all ? INT_MAX : idItem->data(Qt::UserRole).toInt();
    const int n = g_bbsCache->countOlderThan(node, msgId);
    if (n <= 0) {
        m_status->setText(all ? QString("Nothing cached for %1.").arg(node)
                              : QString("Nothing cached for %1 older than %2.").arg(node).arg(msgId));
        return;
    }
    QMessageBox box(QMessageBox::Warning, all ? "Clear the cache of this node" : "Clear older cached bulletins",
        all ? QString("Remove from the cache ALL %1 bulletin%2 of %3?").arg(n).arg(n == 1 ? "" : "s").arg(node)
            : QString("Remove from the cache ALL %1 bulletin%2 of %3 older than #%4?")
                  .arg(n).arg(n == 1 ? "" : "s").arg(node).arg(msgId),
        QMessageBox::Yes | QMessageBox::No, this);
    box.setInformativeText(all
        ? QString("Every cached bulletin of %1 is removed, read (green) or not. Other nodes keep "
                  "theirs.\nThe BBS itself is not touched. This cannot be undone.").arg(node)
        : QString("Every cached bulletin of %1 numbered below %2 is removed, read (green) or not. "
                  "#%2 and the newer ones stay.\nThe BBS itself is not touched. This cannot be undone.")
              .arg(node).arg(msgId));
    box.setDefaultButton(QMessageBox::No);
    if (box.exec() != QMessageBox::Yes) {
        m_status->setText("Nothing removed.");
        return;
    }
    const int removed = g_bbsCache->clearOlderThan(node, msgId);
    refreshCurrent();
    if (!all)
        for (int r = 0; r < m_table->rowCount(); ++r)     // stay on the bulletin we were on
            if (m_table->item(r, 0) && m_table->item(r, 0)->data(Qt::UserRole).toInt() == msgId) {
                m_table->setCurrentCell(r, 0);
                break;
            }
    m_status->setText(removed < 0 ? QString("Could not clear the cache of %1.").arg(node)
                      : all ? QString("Removed all %1 cached bulletin%2 of %3.")
                                  .arg(removed).arg(removed == 1 ? "" : "s").arg(node)
                      : QString("Removed %1 cached bulletin%2 of %3 older than #%4.")
                            .arg(removed).arg(removed == 1 ? "" : "s").arg(node).arg(msgId));
}

void Bbs2Window::onRowClicked()
{
    // Single click: if the body is cached (green row), show it immediately.
    displayRow(m_table->currentRow(), /*fetchIfMissing=*/false);
}

void Bbs2Window::onRowActivated()
{
    // Double click: show if cached, otherwise fetch it live.
    displayRow(m_table->currentRow(), /*fetchIfMissing=*/true);
}

void Bbs2Window::displayRow(int row, bool fetchIfMissing)
{
    if (row < 0) return;
    QTableWidgetItem *idItem = m_table->item(row, 0);
    if (!idItem) return;
    int msgId = idItem->data(Qt::UserRole).toInt();
    QString node = currentNode();

    QString body = g_bbsCache ? g_bbsCache->getCachedMessage(node, msgId) : QString();
    if (!body.isEmpty()) {                       // cached — single click shows it
        showMessage(row, body);
        m_status->setText(QString("Message %1 (from cache).").arg(msgId));
        return;
    }
    if (!fetchIfMissing) {                        // single click, not cached
        m_status->setText(QString("Message %1 not cached — double-click to fetch.")
                          .arg(msgId));
        return;
    }
    if (!canSend()) {                // not in a BBS — don't send
        m_status->setText(QString("Not connected to a BBS — can't fetch message %1 "
                                  "(cache browsing only).").arg(msgId));
        return;
    }

    // Double click, not cached — fetch it live: send "R <n>" over the active
    // session. The BBS cache captures the reply and emits messageStored(),
    // caught below to fill the pane. Needs the session at the BBS prompt.
    m_pendingNode  = node;
    m_pendingMsgId = msgId;
    showNotice(QString("Reading message %1 from the BBS…").arg(msgId));
    m_status->setText(QString("Sent R %1 — waiting for the BBS reply…").arg(msgId));
    sendBbs(QString("R %1").arg(msgId));
}

// ---- compose / reply -------------------------------------------------------

static QString bbsCallOf(const QString &node)
{
    return node.section('-', 0, 0).toUpper();        // VA2OPS-7 -> VA2OPS
}

static void runComposer(QWidget *parent, BulletinComposer &dlg, bool liveOk)
{
    dlg.setLiveSendAllowed(liveOk);
    if (dlg.exec() != QDialog::Accepted) return;
    if (dlg.action() == BulletinComposer::SendLive && !liveBulletinSend(dlg.result()))
        QMessageBox::warning(parent, "Not sent",
            "No live BBS session (or a send is already running).\n"
            "It was saved to Pending (BBS ▸ Bulletins…) — you can send it later.");
}

void Bbs2Window::compose()
{
    BulletinComposer dlg(this);
    dlg.prefill("B", QString(), QString(), bbsCallOf(currentNode()));
    runComposer(this, dlg, canSend());
}

void Bbs2Window::reply()
{
    if (m_curFrom.isEmpty()) return;
    // To the sender, as a personal message; switch Type to Bulletin in the
    // composer (and set the category) to answer the group instead.
    QString t = m_curTitle;
    if (!t.startsWith("Re:", Qt::CaseInsensitive)) t = "Re: " + t;
    BulletinComposer dlg(this);
    dlg.setWindowTitle("LiaisonOS — Reply");
    dlg.prefill("P", m_curFrom.section('@', 0, 0).trimmed(), t, bbsCallOf(currentNode()));
    runComposer(this, dlg, canSend());
}

// ---- reading pane ------------------------------------------------------------

BbsMessageParts parseBbsMessage(const QString &raw)
{
    // The BBS's own header keys (LinBPQ "R n"); anything else ends the header.
    static const QStringList known = {
        "from", "to", "type/status", "type", "status", "date/time", "date",
        "bid", "title", "subject", "size", "via", "cc" };
    BbsMessageParts m;
    const QStringList lines = QString(raw).replace("\r\n", "\n").replace('\r', '\n').split('\n');
    int i = 0;
    while (i < lines.size() && lines.at(i).trimmed().isEmpty()) ++i;   // leading blanks
    const int start = i;
    for (; i < lines.size(); ++i) {
        const QString l = lines.at(i);
        const int colon = l.indexOf(':');
        if (colon <= 0) break;
        const QString key = l.left(colon).trimmed();
        if (!known.contains(key.toLower())) break;
        const QString val = l.mid(colon + 1).trimmed();
        if (key.compare("title", Qt::CaseInsensitive) == 0
            || key.compare("subject", Qt::CaseInsensitive) == 0) {
            m.title = val;
            ++i;
            break;                      // the BBS header ends with Title
        } else
            m.headers << qMakePair(key, val);
    }
    if (m.headers.isEmpty() && m.title.isEmpty()) {     // not a BBS header: all body
        i = start;
    } else if (i < lines.size() && lines.at(i).trimmed().isEmpty()) {
        ++i;                                            // the blank line after the header
    }
    QStringList body = lines.mid(i);
    while (!body.isEmpty() && body.last().trimmed().isEmpty()) body.removeLast();
    m.body = body.join('\n');
    return m;
}

void Bbs2Window::showNotice(const QString &text)
{
    m_hdr->hide();
    m_curFrom.clear();
    m_replyBtn->setEnabled(false);
    m_read->setPlainText(text);
}

void Bbs2Window::showMessage(int row, const QString &raw)
{
    const BbsMessageParts m = parseBbsMessage(raw);

    // What the list already knows fills in anything the message lacks.
    auto cell = [this, row](int c) {
        QTableWidgetItem *it = (row >= 0) ? m_table->item(row, c) : nullptr;
        return it ? it->text().trimmed() : QString();
    };
    QList<QPair<QString, QString>> h = m.headers;
    auto has = [&h](const QString &k) {
        for (const auto &p : h) if (p.first.startsWith(k, Qt::CaseInsensitive)) return true;
        return false;
    };
    if (!has("From") && !cell(4).isEmpty()) h.prepend(qMakePair(QString("From"), cell(4)));
    if (!has("To")   && !cell(3).isEmpty()) h.append(qMakePair(QString("To"), cell(3)));
    if (!has("Date") && !cell(1).isEmpty()) h.append(qMakePair(QString("Date"), cell(1)));
    if (!has("Type") && !cell(2).isEmpty()) h.append(qMakePair(QString("Type"), cell(2)));
    QString title = m.title.isEmpty() ? cell(5) : m.title;

    m_hdrTitle->setText(title.isEmpty() ? QStringLiteral("(no subject)") : title);
    // Date and Bid go right (right-aligned, Bid under the date); the rest left.
    QString left = "<table cellspacing='0' cellpadding='1'>";
    QString right = "<table cellspacing='0' cellpadding='1' align='right'>";
    for (const auto &p : h) {
        const QString k = p.first.toHtmlEscaped(), v = p.second.toHtmlEscaped();
        if (p.first.startsWith("Date", Qt::CaseInsensitive)
            || p.first.compare("Bid", Qt::CaseInsensitive) == 0)
            right += QString("<tr><td align='right' style='padding-right:8px; color:#FFA500;'><b>%1</b></td>"
                             "<td align='right'>%2</td></tr>").arg(k, v);
        else
            left += QString("<tr><td style='padding-right:10px; color:#FFA500;'><b>%1</b></td>"
                            "<td>%2</td></tr>").arg(k, v);
    }
    m_hdrFields->setText(left + "</table>");
    m_hdrRight->setText(right + "</table>");
    m_hdr->show();
    m_read->setPlainText(m.body);

    auto val = [&h](const QString &k) {
        for (const auto &p : h) if (p.first.startsWith(k, Qt::CaseInsensitive)) return p.second;
        return QString();
    };
    m_curFrom  = val("From");
    m_curTo    = val("To");
    m_curType  = val("Type");
    m_curTitle = title;
    m_replyBtn->setEnabled(!m_curFrom.isEmpty());
    m_read->moveCursor(QTextCursor::Start);
}

void Bbs2Window::markRowCached(int msgId)
{
    QBrush green(QColor(0, 150, 0));
    for (int r = 0; r < m_table->rowCount(); ++r) {
        QTableWidgetItem *idItem = m_table->item(r, 0);
        if (idItem && idItem->data(Qt::UserRole).toInt() == msgId) {
            for (int c = 0; c < m_table->columnCount(); ++c)
                if (QTableWidgetItem *it = m_table->item(r, c))
                    it->setForeground(green);
            return;
        }
    }
}

void Bbs2Window::onMessageStored(const QString &node, int msgId)
{
    if (msgId != m_pendingMsgId || node != m_pendingNode)
        return;
    m_pendingMsgId = -1;
    QString body = g_bbsCache ? g_bbsCache->getCachedMessage(node, msgId) : QString();
    if (!body.isEmpty()) {
        int row = -1;
        for (int r = 0; r < m_table->rowCount(); ++r)
            if (QTableWidgetItem *it = m_table->item(r, 0))
                if (it->data(Qt::UserRole).toInt() == msgId) row = r;
        showMessage(row, body);
        m_status->setText(QString("Message %1 (fetched).").arg(msgId));
        markRowCached(msgId);                     // now cached — turn the row green
    } else {
        m_status->setText(QString("Message %1 received, but no body captured.").arg(msgId));
    }
}

void Bbs2Window::sendBbs(const QString &cmd)
{
    const bool quiet = m_embedded ? (g_node2 && g_node2->noTerminal())   // Node 2.0's global box
                                  : (m_noTerm && m_noTerm->isChecked());
    if (quiet)
        liveSendBbsCommandQuiet(cmd);
    else
        liveSendBbsCommand(cmd);
}

void Bbs2Window::applyLayout(bool vertical)
{
    // Vertical = mail-client view: the list as a column on the left, the
    // selected message (header on top, body under it) on the right.
    m_split->setOrientation(vertical ? Qt::Horizontal : Qt::Vertical);
    const int total = vertical ? m_split->width() : m_split->height();
    const int t = total > 100 ? total : 1000;
    m_split->setSizes(vertical ? QList<int>{ t * 2 / 5, t * 3 / 5 }
                               : QList<int>{ t * 3 / 5, t * 2 / 5 });
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // The list column is narrow there: #, Date, From and Subject, like a mail
    // client (Type and To/@ still show in the message header).
    m_table->setColumnHidden(2, vertical);
    m_table->setColumnHidden(3, vertical);
}

bool Bbs2Window::canSend() const
{
    return liveSessionConnected() && !m_locked;
}

void Bbs2Window::setEmbeddedLock(bool locked, const QString &why)
{
    if (m_locked == locked && m_lockWhy == why) return;
    const bool entering = m_locked && !locked;
    m_locked = locked;
    m_lockWhy = why;
    updateCommandState();
    if (locked && m_embedded && m_view == ViewLastList) m_view = ViewLatest;   // LM needs the BBS
    if (locked && m_embedded) refreshCurrent();     // offline / at the node: this node's cache
    if (entering && m_embedded) {        // just entered the BBS: show this node's list
        reloadNodes();
        refreshCurrent();
    }
}

void Bbs2Window::setEmbedded(bool on)
{
    m_embedded = on;
    m_nodeCombo->setVisible(!on);
    m_nodeTitle->setVisible(!on);
    m_noTerm->setVisible(!on);           // Node 2.0 has one global "No terminal"
    m_pickShown = false;
    if (on) updateCommandState();        // offline: the node picker comes back
}
