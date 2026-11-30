/*
 * Node 2.0 — the node's menu as tabs. See Node2Window.h.
 *
 * Author : Sylvain Deguire (VA2OPS)
 */
#include "Node2Window.h"
#include "Bbs2Window.h"
#include "N2Views.h"
#include <QStackedWidget>
#include <QSplitter>
#include <QApplication>
#include <QPalette>
#include <QEvent>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTabWidget>
#include <QPlainTextEdit>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QCheckBox>
#include <QFontDatabase>
#include <QScrollBar>
#include <QRegularExpression>
#include <QSettings>
#include <QTextCursor>
#include <QTimer>

QString GetConfPath();

Node2Window *g_node2 = nullptr;

// LinBPQ's "?" reply: "[ALIAS:CALL} ]APP1 APP2 ... CONNECT BYE INFO NODES
// PORTS ROUTES USERS[ MHEARD]" — the applications come first, then this fixed
// built-in list (Cmd.c CMDLIST). Everything before CONNECT is an application.
static const QRegularExpression kMenuLine(
    QStringLiteral("^(?:(\\S+?):(\\S+?)\\}\\s*)?(.*?)\\bCONNECT BYE INFO NODES PORTS ROUTES USERS\\b"));
// Node replies are prefixed "ALIAS:CALL} " — that names the node.
static const QRegularExpression kNodePrefix(QStringLiteral("^(\\S+?):(\\S+?)\\}"));
// A LiaisonOS node app signs its banner: "[LiaisonOS:WX-1.0:N2]".
static const QRegularExpression kAppSig(
    QStringLiteral("\\[LiaisonOS:([A-Za-z0-9_]+)-([0-9.]+):N(\\d+)\\]"));
static const char *kOurSig = "[LiaisonOS:QtTermTCP-2.5:N2]";

// Connect button colours: green = Connect, orange = Connecting…, red = Disconnect.
// Command fields: white with black text in Light and Dark, so a live field
// never looks disabled; grey only while it really is (not in the app).
static const char *kCmdField =
    "QLineEdit { background:#ffffff; color:#000000; border:1px solid #888; border-radius:3px; padding:3px 5px; }"
    "QLineEdit:disabled { background:#c8c8c8; color:#555555; }";

static void paintConnect(QPushButton *b, const QString &bg)
{
    const QString css = bg.isEmpty() ? QString() : QString(
        "QPushButton { background:%1; color:white; font-weight:bold; border:1px solid #00000040;"
        " border-radius:4px; padding:4px 6px; }"
        "QPushButton:hover { background:%1; border:1px solid white; }"
        "QPushButton:disabled { background:#9e9e9e; color:#f0f0f0; }").arg(bg);
    if (b->styleSheet() != css) b->setStyleSheet(css);   // only on a change (2 s timer)
}

Node2Window::Node2Window(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("LiaisonOS — Node 2.0");
    setWindowFlags(windowFlags() | Qt::WindowMinMaxButtonsHint);   // maximize / minimize
    resize(820, 560);
    m_sess = liveActiveSession();

    QVBoxLayout *main = new QVBoxLayout(this);

    // --- top bar ---------------------------------------------------------
    QHBoxLayout *bar = new QHBoxLayout();
    m_nodeLabel = new QLabel("Node: —");
    QFont bold = m_nodeLabel->font(); bold.setBold(true); m_nodeLabel->setFont(bold);
    bar->addWidget(m_nodeLabel);
    bar->addStretch();
    m_menuBtn = new QPushButton("Menu (?)");
    m_menuBtn->setToolTip("Ask the node for its menu (\"?\"): one tab per application.\n"
                          "Use it at the node prompt, not inside an application.");
    bar->addWidget(m_menuBtn);
    m_noTerm = new QCheckBox("No terminal");
    m_noTerm->setToolTip("Keep this window's traffic out of the terminal: what you send from\n"
                         "the tabs and what the node answers show in the tabs only.\n"
                         "Uncheck to see the raw exchange in the terminal too.");
    m_noTerm->setChecked(QSettings(GetConfPath(), QSettings::IniFormat)
                             .value("Node2/NoTerminal", true).toBool());
    connect(m_noTerm, &QCheckBox::toggled, this, [](bool on) {
        QSettings(GetConfPath(), QSettings::IniFormat).setValue("Node2/NoTerminal", on);
    });
    bar->addWidget(m_noTerm);
    m_dark = new QCheckBox("Dark");
    m_dark->setToolTip("Dark or light colours for the Node 2.0 window.");
    m_dark->setChecked(QSettings(GetConfPath(), QSettings::IniFormat)
                           .value("Node2/Dark", false).toBool());
    connect(m_dark, &QCheckBox::toggled, this, [this](bool on) {
        QSettings(GetConfPath(), QSettings::IniFormat).setValue("Node2/Dark", on);
        applyTheme(on);
    });
    bar->addWidget(m_dark);
    main->addLayout(bar);

    // --- tabs: Node first, then one per application ------------------------
    m_tabs = new QTabWidget();
    QWidget *nodePage = new QWidget();
    QVBoxLayout *nl = new QVBoxLayout(nodePage);
    nl->setContentsMargins(4, 4, 4, 4);
    m_nodeView = makeView();
    nl->addWidget(m_nodeView, 1);
    m_nodeBanner = new QLabel();
    m_nodeBanner->setWordWrap(true);
    m_nodeBanner->setStyleSheet("background:#5a3a00; color:#ffd27f; padding:4px;");
    m_nodeBanner->hide();
    nl->addWidget(m_nodeBanner);
    m_nodeInput = new QLineEdit();
    m_nodeInput->setPlaceholderText("Type a node command and press Enter");
    m_nodeInput->setStyleSheet(kCmdField);
    QHBoxLayout *nrow = new QHBoxLayout();
    nrow->addWidget(m_nodeInput, 1);
    QPushButton *nodeClear = new QPushButton("Clear");
    nodeClear->setToolTip("Clear this tab's view (nothing is sent to the node).");
    connect(nodeClear, &QPushButton::clicked, m_nodeView, &QPlainTextEdit::clear);
    nrow->addWidget(nodeClear);
    nl->addLayout(nrow);
    m_tabs->addTab(nodePage, "Node");
    main->addWidget(m_tabs, 1);

    m_status = new QLabel();
    main->addWidget(m_status);

    connect(m_menuBtn, &QPushButton::clicked, this, &Node2Window::requestMenu);
    connect(m_nodeInput, &QLineEdit::returnPressed, this, &Node2Window::sendFromNodeTab);

    loadRememberedApps();
    applyTheme(m_dark->isChecked());
    qApp->installEventFilter(this);              // see eventFilter (Dark)
    updateCommandState();
    // Follow the link state (connect / disconnect) without extra hooks.
    QTimer *t = new QTimer(this);
    connect(t, &QTimer::timeout, this, &Node2Window::updateCommandState);
    t->start(2000);
    g_node2 = this;
}

Node2Window::~Node2Window()
{
    if (g_node2 == this) g_node2 = nullptr;
}

bool Node2Window::noTerminal() const
{
    return m_noTerm && m_noTerm->isChecked();
}

bool Node2Window::hidesTerminal(Ui_ListenSession *sess) const
{
    return sess && sess == m_sess && noTerminal();
}

void Node2Window::send(const QString &cmd)
{
    if (noTerminal())
        liveSendCommandNoEcho(cmd);
    else
        liveSendBbsCommand(cmd);
}

QPlainTextEdit *Node2Window::makeView()
{
    QPlainTextEdit *v = new QPlainTextEdit();
    v->setReadOnly(true);
    v->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    v->setMaximumBlockCount(5000);
    return v;
}

void Node2Window::appendTo(QPlainTextEdit *view, const QString &text)
{
    if (!view || text.isEmpty()) return;
    QScrollBar *sb = view->verticalScrollBar();
    const bool atEnd = sb->value() >= sb->maximum() - 2;
    QTextCursor c = view->textCursor();
    c.movePosition(QTextCursor::End);
    c.insertText(text);
    if (atEnd) sb->setValue(sb->maximum());
}

void Node2Window::updateCommandState()
{
    const bool up = liveSessionConnected() && m_sess && m_sess == liveActiveSession();
    if (!up && !m_activeApp.isEmpty())
        backToNode("link down");                     // a drop ends the app too

    const bool atNode = m_activeApp.isEmpty();
    m_menuBtn->setEnabled(up && atNode);
    m_nodeInput->setEnabled(up && atNode);
    if (!atNode) {
        m_nodeBanner->setText(QString("You're in %1 — quit it first (%2) to use the node.")
                                  .arg(m_activeApp, exitHint(m_activeApp)));
        m_nodeBanner->show();
    } else {
        m_nodeBanner->hide();
    }

    for (int i = 1; i < m_tabs->count(); ++i) {
        const QString app = m_appOrder.value(i - 1);
        if (!m_apps.contains(app)) continue;
        AppTab &t = m_apps[app];
        const bool mine = (app == m_activeApp);
        const QString quit = exitCommand(app);
        if (!mine) {
            t.connectBtn->setText("Connect");
            t.connectBtn->setEnabled(up && atNode);
            paintConnect(t.connectBtn, "#2e7d32");
            t.connectBtn->setToolTip(QString("Enter %1 (sends \"%1 S\" — S brings you back to the "
                                             "node when you quit it)").arg(app));
        } else if (m_connectPending) {
            t.connectBtn->setText("Connecting…");
            t.connectBtn->setEnabled(true);          // shown orange; a click does nothing yet
            paintConnect(t.connectBtn, "#FFA500");
        } else if (!quit.isEmpty()) {
            t.connectBtn->setText("Disconnect");
            t.connectBtn->setEnabled(up);
            paintConnect(t.connectBtn, "#c62828");
            t.connectBtn->setToolTip(QString("Leave %1 (sends \"%2\") and go back to the node.")
                                         .arg(app, quit));
        } else {
            t.connectBtn->setText("Connected");      // quit command unknown: type it
            t.connectBtn->setEnabled(false);
            paintConnect(t.connectBtn, "#c62828");
        }
        t.input->setEnabled(up && mine);
        if (!atNode && !mine) {
            t.banner->setText(QString("You're in %1 — quit it first (%2) to use %3.")
                                  .arg(m_activeApp, exitHint(m_activeApp), app));
            t.banner->show();
        } else {
            t.banner->hide();
        }
        m_tabs->setTabText(i, mine ? QString::fromUtf8("● ") + app : app);
        if (t.bbsView) {
            const bool inBbs = up && mine && !m_connectPending;
            t.bbsView->setEmbeddedLock(!inBbs,
                !up ? QStringLiteral("Not connected — cache browsing only.")
                : atNode ? QStringLiteral("Press Connect on this tab to enter the BBS first.")
                : !mine ? QString("You're in %1 — quit it first (%2).").arg(m_activeApp, exitHint(m_activeApp))
                : QStringLiteral("Connecting to the BBS…"));
            // Remember the cache name of this node's BBS while in it, so the
            // bulletins already read (green) can be read here offline.
            const QString key = QString("Node2/%1/bbsCache").arg(m_nodeCall);
            QSettings st(GetConfPath(), QSettings::IniFormat);
            const QString live = t.bbsView->liveCacheNode();
            if (inBbs && !live.isEmpty() && !m_nodeCall.isEmpty()) {
                if (st.value(key).toString() != live) st.setValue(key, live);
            } else if (!m_nodeCall.isEmpty()) {
                t.bbsView->setOfflineNode(st.value(key).toString());
            }
        }
    }
    m_status->setText(!up ? "Not connected — showing what this session saw."
                      : atNode ? QString()
                      : QString("In %1%2.").arg(m_activeApp,
                                                m_connectPending ? " (connecting)" : ""));
}

QString Node2Window::exitCommand(const QString &app) const
{
    // App-specific: there is no standard quit command on a BPQ node.
    // HAMQSL has none: it prints its report and returns to the node by itself.
    static const QMap<QString, QString> known = {
        { "BBS", "B" },      { "RMS", "B" },     { "CHAT", "/B" },
        { "WX", "Q" },       { "QRZ", "Q" },     { "SPACE", "Q" },
        { "WIKI", "Q" },     { "ISDE", "Q" },    { "APRS", "Q" },
        { "INET", "q" },     { "NEWS", "q" },    { "AIRBRIEF", "q" },
        { "CLAUDE", "q" },   { "GEMINI", "q" },
        { "FTP", "q" },
        { "VOACAP", "quit" }, { "FTPP", "QUIT" } };
    return known.value(app.toUpper());
}

QString Node2Window::exitHint(const QString &app) const
{
    const QString c = exitCommand(app);
    return c.isEmpty() ? QStringLiteral("its quit command") : QString("type %1").arg(c);
}

void Node2Window::quitApp(const QString &app)
{
    const QString cmd = exitCommand(app);
    if (app != m_activeApp || cmd.isEmpty() || !m_apps.contains(app) || !liveSessionConnected())
        return;
    appendTo(m_apps[app].view, cmd + "\n");
    send(cmd);                                  // "Returned to Node" then unlocks
}

QPlainTextEdit *Node2Window::activeView() const
{
    if (!m_activeApp.isEmpty() && m_apps.contains(m_activeApp))
        return m_apps.value(m_activeApp).view;
    return m_nodeView;
}

void Node2Window::enterApp(const QString &app)
{
    m_activeApp = app;
    m_connectPending = true;
    for (int i = 1; i < m_tabs->count(); ++i)
        if (m_appOrder.value(i - 1) == app) m_tabs->setCurrentIndex(i);
    updateCommandState();
}

void Node2Window::backToNode(const QString &why)
{
    if (m_activeApp.isEmpty()) return;
    appendTo(activeView(), QString("\n─── left %1 (%2) ───\n").arg(m_activeApp, why));
    if (m_apps.contains(m_activeApp) && m_apps[m_activeApp].n2)
        m_apps[m_activeApp].n2->setLive(false);
    m_activeApp.clear();
    m_connectPending = false;
    updateCommandState();
}

void Node2Window::connectApp(const QString &app)
{
    updateCommandState();
    if (!m_activeApp.isEmpty() || !liveSessionConnected()) return;
    const QString cmd = app + " S";            // S: back to the node when it ends
    if (m_apps.contains(app)) appendTo(m_apps[app].view, cmd + "\n");
    enterApp(app);
    send(cmd);
}

void Node2Window::sendFromAppTab(const QString &app)
{
    if (app != m_activeApp || !m_apps.contains(app)) return;
    AppTab &t = m_apps[app];
    const QString cmd = t.input->text();
    appendTo(t.view, cmd + "\n");
    if (t.bbsView) t.bbsView->followTypedCommand(cmd);   // R n opens it, L.. fills the list
    send(cmd);
    t.input->clear();
}

void Node2Window::requestMenu()
{
    updateCommandState();
    if (!m_menuBtn->isEnabled()) return;
    appendTo(m_nodeView, "?\n");
    send("?");
}

void Node2Window::sendFromNodeTab()
{
    const QString cmd = m_nodeInput->text();
    updateCommandState();
    if (!m_nodeInput->isEnabled()) return;
    appendTo(m_nodeView, cmd + "\n");
    // Typing an application's name here enters it as well: follow it.
    const QString first = cmd.trimmed().section(' ', 0, 0).toUpper();
    if (m_apps.contains(first)) {
        appendTo(m_apps[first].view, cmd + "\n");
        enterApp(first);
    }
    send(cmd);
    m_nodeInput->clear();
}

// ---- received data ----------------------------------------------------------

void Node2Window::feed(Ui_ListenSession *sess, const char *data, int len, bool quiet)
{
    if (!sess || sess != m_sess) return;

    // Clean like the BBS cache: drop Telnet IAC sequences and control bytes,
    // keep CR/LF, printable ASCII and UTF-8 high bytes.
    QByteArray clean;
    clean.reserve(len);
    const unsigned char *src = reinterpret_cast<const unsigned char *>(data);
    bool skipIAC = false;
    for (int i = 0; i < len; ++i) {
        const unsigned char c = src[i];
        if (c == 0xFF) { skipIAC = true; continue; }
        if (skipIAC) {
            if (c >= 0xFB && c <= 0xFE) continue;
            skipIAC = false;
            continue;
        }
        if (c == '\r' || c == '\n' || (c >= 0x20 && c != 0x7F))
            clean.append(static_cast<char>(c));
    }
    if (clean.isEmpty()) return;

    // Lines end with CR on a BPQ node: complete lines are shown and parsed;
    // an unterminated tail (a prompt) waits for the rest.
    m_lineBuf.append(clean);
    int pos;
    while ((pos = m_lineBuf.indexOf('\r')) != -1 || (pos = m_lineBuf.indexOf('\n')) != -1) {
        const QString line = QString::fromUtf8(m_lineBuf.left(pos));
        m_lineBuf.remove(0, pos + 1);
        if (!m_lineBuf.isEmpty() && m_lineBuf.at(0) == '\n') m_lineBuf.remove(0, 1);
        if (!quiet) appendTo(activeView(), line + "\n");   // the tab of whoever is talking now
        handleLine(line.trimmed());             // may switch app <-> node
    }
    // A prompt with no line end: show it now (it is what the operator answers).
    if (!m_lineBuf.isEmpty() && m_lineBuf.size() < 120) {
        const QString tail = QString::fromUtf8(m_lineBuf);
        if (tail.trimmed().endsWith('>') || tail.trimmed().endsWith('}') || tail.trimmed().endsWith(':')) {
            if (!quiet) appendTo(activeView(), tail);
            m_lineBuf.clear();
        }
    }
}

void Node2Window::handleLine(const QString &line)
{
    if (line.isEmpty()) return;

    // The app ended (entered with the S flag): LinBPQ says so.
    if (line.startsWith("Returned to Node", Qt::CaseInsensitive)) {
        backToNode("returned to node");
        return;
    }
    // Right after Connect, a node-prefixed reply tells whether we got in:
    // "...} Connected to BBS" = in; anything else from the node = refused.
    if (m_connectPending && kNodePrefix.match(line).hasMatch()) {
        if (line.contains("Connected to", Qt::CaseInsensitive)) {
            m_connectPending = false;
            updateCommandState();
        } else {
            backToNode("the node answered: " + line.section('}', 1).trimmed());
        }
        return;
    }
    // App output that is not the node talking: we are in.
    if (m_connectPending && !m_activeApp.isEmpty()) {
        m_connectPending = false;
        updateCommandState();
    }

    // Inside an app: its Node 2.0 signature and data lines.
    if (!m_activeApp.isEmpty() && m_apps.contains(m_activeApp) && m_apps[m_activeApp].n2) {
        AppTab &t = m_apps[m_activeApp];
        const QRegularExpressionMatch sig = kAppSig.match(line);
        if (sig.hasMatch() && sig.captured(1).compare(m_activeApp, Qt::CaseInsensitive) == 0
            && sig.captured(3).toInt() >= 2) {
            setSigned(m_activeApp, true);
            appendTo(t.view, QString(kOurSig) + "\n");
            send(kOurSig);                      // the app switches to N2 mode
            return;
        }
        const QString tag = "@" + m_activeApp.toUpper() + "|";
        const int at = line.indexOf(tag);
        if (at >= 0) {
            const QStringList f = line.mid(at + tag.size()).split('|');
            if (f.value(0).compare("HELLO", Qt::CaseInsensitive) == 0) {
                setSigned(m_activeApp, true);
                t.n2->setLive(true);
            }
            t.n2->dataLine(f);
            return;
        }
    }

    const QRegularExpressionMatch np = kNodePrefix.match(line);
    if (np.hasMatch() && np.captured(2).contains(QRegularExpression("\\d"))) {
        m_nodeAlias = np.captured(1);
        m_nodeCall  = np.captured(2).toUpper();
        m_nodeLabel->setText(QString("Node: %1 (%2)").arg(m_nodeCall, m_nodeAlias));
    }

    const QRegularExpressionMatch m = kMenuLine.match(line);
    if (!m.hasMatch()) return;
    if (!m.captured(2).isEmpty()) {
        m_nodeAlias = m.captured(1);
        m_nodeCall  = m.captured(2).toUpper();
        m_nodeLabel->setText(QString("Node: %1 (%2)").arg(m_nodeCall, m_nodeAlias));
    }
    QStringList apps;
    for (const QString &a : m.captured(3).split(' ', Qt::SkipEmptyParts))
        if (!apps.contains(a.toUpper())) apps << a.toUpper();
    setApps(apps, true);
    m_status->setText(QString("Menu received: %1 application%2.")
                          .arg(apps.size()).arg(apps.size() == 1 ? "" : "s"));
}

// ---- application tabs ----------------------------------------------------------

void Node2Window::setApps(const QStringList &apps, bool remember)
{
    // Tabs follow the node's menu order; an app that left the menu keeps its
    // tab (its history) only while it has some.
    for (const QString &a : apps) {
        if (m_apps.contains(a)) continue;
        AppTab t;
        t.page = new QWidget();
        QVBoxLayout *l = new QVBoxLayout(t.page);
        l->setContentsMargins(4, 4, 4, 4);
        t.view = makeView();
        t.view->setPlaceholderText(QString("%1 — nothing exchanged with this application yet "
                                           "in this session. Press Connect to enter it.").arg(a));
        if (a == "BBS") {
            // The BBS tab is the BBS 2.0 view (list + reading pane), with the
            // BBS's own text in a smaller pane underneath.
            t.bbsView = new Bbs2Window(t.page);
            t.bbsView->setWindowFlags(Qt::Widget);
            t.bbsView->setEmbedded(true);          // this connection's node only
            t.bbsView->setMinimumSize(0, 0);
            QSplitter *sp = new QSplitter(Qt::Vertical);
            sp->addWidget(t.bbsView);
            sp->addWidget(t.view);
            sp->setStretchFactor(0, 4);
            sp->setStretchFactor(1, 1);
            l->addWidget(sp, 1);
        } else if ((t.n2 = makeN2View(a))) {
            // An app with a Node 2.0 view: the view once it has signed, the
            // raw text one click away.
            t.stack = new QStackedWidget();
            t.stack->addWidget(t.n2);
            t.stack->addWidget(t.view);
            t.stack->setCurrentWidget(t.view);
            l->addWidget(t.stack, 1);
            t.rawBox = new QCheckBox("Raw");
            t.rawBox->setToolTip("Show the raw text exchanged with the application.");
            t.rawBox->hide();
            connect(t.rawBox, &QCheckBox::toggled, this, [this, a](bool raw) {
                if (!m_apps.contains(a)) return;
                AppTab &x = m_apps[a];
                x.stack->setCurrentWidget(raw || !x.n2Signed ? static_cast<QWidget *>(x.view)
                                                             : static_cast<QWidget *>(x.n2));
            });
            connect(t.n2, &N2AppView::sendLine, this, [this, a](const QString &cmd) {
                if (a != m_activeApp || !m_apps.contains(a)) return;
                appendTo(m_apps[a].view, cmd + "\n");
                send(cmd);
            });
        } else {
            l->addWidget(t.view, 1);
        }
        t.banner = new QLabel();
        t.banner->setWordWrap(true);
        t.banner->setStyleSheet("background:#5a3a00; color:#ffd27f; padding:4px;");
        t.banner->hide();
        l->addWidget(t.banner);
        // One row on top: Connect / Disconnect first, then the app's own
        // options (BBS bar, WX controls), Clear (and Raw) on the right.
        t.connectBtn = new QPushButton("Connect");
        t.connectBtn->setToolTip(QString("Enter %1 (sends \"%1 S\" — S brings you back to the "
                                         "node when you quit it)").arg(a));
        t.connectBtn->setMinimumWidth(124);         // fits "Connecting…" in bold
        QPushButton *clearBtn = new QPushButton("Clear");
        clearBtn->setToolTip(QString("Clear the %1 tab's text (nothing is sent).").arg(a));
        connect(clearBtn, &QPushButton::clicked, t.view, &QPlainTextEdit::clear);
        if (t.bbsView) {
            QHBoxLayout *bar = t.bbsView->toolbar();
            bar->insertWidget(0, t.connectBtn);
            bar->insertSpacing(1, 12);
            bar->addWidget(clearBtn);
        } else {
            QHBoxLayout *top = new QHBoxLayout();
            top->addWidget(t.connectBtn);
            if (t.n2) {
                top->addSpacing(12);
                top->addWidget(t.n2->controls(), 1);
            } else {
                top->addStretch();
            }
            top->addWidget(clearBtn);
            if (t.rawBox) top->addWidget(t.rawBox);
            l->insertLayout(0, top);
        }
        // The bottom keeps only the typing field.
        t.input = new QLineEdit();
        t.input->setPlaceholderText(QString("Type to %1 and press Enter (after Connect)").arg(a));
        t.input->setStyleSheet(kCmdField);
        l->addWidget(t.input);
        // One button: Connect at the node, Disconnect (the app's quit command) in it.
        connect(t.connectBtn, &QPushButton::clicked, this, [this, a] {
            if (a == m_activeApp) { if (!m_connectPending) quitApp(a); }   // not while Connecting…
            else connectApp(a);
        });
        connect(t.input, &QLineEdit::returnPressed, this, [this, a] { sendFromAppTab(a); });
        m_apps.insert(a, t);
        if (t.n2) {
            const bool known = !m_nodeCall.isEmpty() && QSettings(GetConfPath(), QSettings::IniFormat)
                .value(QString("Node2/%1/n2/%2").arg(m_nodeCall, a)).toBool();
            setSigned(a, known);                // signed on a past visit: view at once
        }
    }
    // Rebuild the order: Node, then the menu's apps, then leftovers.
    while (m_tabs->count() > 1) m_tabs->removeTab(1);
    QStringList order = apps;
    for (const QString &a : m_appOrder)
        if (!order.contains(a) && m_apps.contains(a)
            && !m_apps[a].view->toPlainText().isEmpty())
            order << a;
    for (const QString &a : order) m_tabs->addTab(m_apps[a].page, a);
    m_appOrder = order;
    if (m_dark) applyTheme(m_dark->isChecked());   // the new tabs too
    if (m_menuBtn) updateCommandState();       // lock state + titles on the new tabs

    if (remember && !m_nodeCall.isEmpty()) {
        QSettings s(GetConfPath(), QSettings::IniFormat);
        s.setValue(QString("Node2/%1/apps").arg(m_nodeCall), apps);
        s.setValue(QString("Node2/%1/alias").arg(m_nodeCall), m_nodeAlias);
        s.setValue("Node2/lastNode", m_nodeCall);
    }
}

// Dark theme: one style sheet on the window, inherited by every tab, the
// embedded BBS 2.0 view, the WX view and dialogs opened from them. Light =
// the system's own colours. Orange (#FFA500) accents as everywhere in LiaisonOS.
void Node2Window::applyTheme(bool dark)
{
    // Every rule is scoped "Node2Window ..." so it outranks a general rule
    // (e.g. "QLabel { color: black }") from the system theme or desktop Qt settings.
    static const char *kDark =
        "Node2Window, Node2Window QWidget { background:#1e1e1e; color:#e0e0e0; }"
        "Node2Window QLabel, Node2Window QCheckBox, Node2Window QRadioButton, Node2Window QGroupBox"
        " { color:#e0e0e0; background:transparent; }"
        "Node2Window QLabel:disabled, Node2Window QCheckBox:disabled { color:#8a8a8a; }"
        "Node2Window QPlainTextEdit, Node2Window QTextBrowser, Node2Window QTextEdit, Node2Window QLineEdit,"
        " Node2Window QTableWidget, Node2Window QTableView, Node2Window QListView, Node2Window QSpinBox {"
        " background:#121212; color:#e0e0e0; border:1px solid #444;"
        " selection-background-color:#FFA500; selection-color:#000; }"
        "Node2Window QTableWidget, Node2Window QTableView { gridline-color:#333; }"
        "Node2Window QComboBox { background:#121212; color:#e0e0e0; border:1px solid #555; border-radius:3px; padding:2px 6px; }"
        "Node2Window QComboBox QAbstractItemView, Node2Window QAbstractItemView { background:#121212; color:#e0e0e0;"
        " selection-background-color:#FFA500; selection-color:#000; }"
        "Node2Window QHeaderView, Node2Window QHeaderView::section { background:#2a2a2a; color:#e0e0e0;"
        " border:1px solid #444; padding:3px; }"
        "Node2Window QTableCornerButton::section { background:#2a2a2a; border:1px solid #444; }"
        "Node2Window QPushButton { background:#333; color:#e0e0e0; border:1px solid #555; border-radius:4px; padding:4px 10px; }"
        "Node2Window QPushButton:hover { border-color:#FFA500; }"
        "Node2Window QPushButton:disabled { color:#777; border-color:#3a3a3a; }"
        "Node2Window QTabWidget::pane { border:1px solid #444; }"
        "Node2Window QTabBar::tab { background:#2a2a2a; color:#bbb; border:1px solid #444; padding:5px 12px; }"
        "Node2Window QTabBar::tab:selected { background:#1e1e1e; color:#FFA500; border-bottom-color:#1e1e1e; }"
        "Node2Window QCheckBox { spacing:6px; }"
        "Node2Window QCheckBox::indicator { width:13px; height:13px; border:1px solid #999; background:#121212; border-radius:2px; }"
        "Node2Window QCheckBox::indicator:checked { background:#FFA500; border-color:#FFA500; }"
        "Node2Window QSplitter::handle { background:#333; }"
        "Node2Window QScrollBar:vertical, Node2Window QScrollBar:horizontal { background:#1e1e1e; }"
        "Node2Window QScrollBar::handle { background:#444; border-radius:4px; }"
        "QToolTip { background:#2a2a2a; color:#e0e0e0; border:1px solid #FFA500; }";
    // A full dark palette too: widgets drawn by the system (GTK) theme take
    // their colours from the palette, not from the style sheet.
    QPalette pal = QApplication::palette();
    if (dark) {
        const QColor bg("#1e1e1e"), base("#121212"), text("#e0e0e0"), dim("#8a8a8a"), btn("#333333");
        for (QPalette::ColorGroup g : { QPalette::Active, QPalette::Inactive, QPalette::Disabled }) {
            const bool off = (g == QPalette::Disabled);
            pal.setColor(g, QPalette::Window, bg);
            pal.setColor(g, QPalette::WindowText, off ? dim : text);
            pal.setColor(g, QPalette::Base, base);
            pal.setColor(g, QPalette::AlternateBase, QColor("#1a1a1a"));
            pal.setColor(g, QPalette::Text, off ? dim : text);
            pal.setColor(g, QPalette::Button, btn);
            pal.setColor(g, QPalette::ButtonText, off ? dim : text);
            pal.setColor(g, QPalette::BrightText, Qt::white);
            pal.setColor(g, QPalette::ToolTipBase, QColor("#2a2a2a"));
            pal.setColor(g, QPalette::ToolTipText, text);
            pal.setColor(g, QPalette::Highlight, QColor("#FFA500"));
            pal.setColor(g, QPalette::HighlightedText, Qt::black);
            pal.setColor(g, QPalette::Link, QColor("#FFA500"));
            pal.setColor(g, QPalette::PlaceholderText, dim);
            pal.setColor(g, QPalette::Light, QColor("#444444"));
            pal.setColor(g, QPalette::Midlight, QColor("#3a3a3a"));
            pal.setColor(g, QPalette::Mid, QColor("#2a2a2a"));
            pal.setColor(g, QPalette::Dark, QColor("#111111"));
            pal.setColor(g, QPalette::Shadow, Qt::black);
        }
    }
    // Every widget gets it explicitly: tabs are built before they are attached
    // to this window, and under a parent window that has a style sheet of its
    // own (QtTermTCP's main window) those widgets keep the colours they were
    // created with - labels stayed black in Dark.
    setPalette(pal);
    for (QWidget *w : findChildren<QWidget *>())
        w->setPalette(pal);
    setStyleSheet(QString());                    // force a full re-polish
    setStyleSheet(dark ? QString::fromLatin1(kDark) : QString());

    // Labels and check boxes: their text colour set on each one directly. A
    // widget's own style sheet always wins, so it no longer depends on the
    // colours reaching it through its parents (in QtTermTCP they did not:
    // values such as the BBS header's "VA2OPS" or WX's "Prov" stayed black).
    // Only the ones set here are cleared again in Light; a label with a style
    // of its own (the yellow banners) is left alone.
    static const char *kMark = "n2ThemeText";
    const QString own = dark ? QStringLiteral("color:#e0e0e0;") : QString();
    for (QWidget *w : findChildren<QWidget *>()) {
        if (!qobject_cast<QLabel *>(w) && !qobject_cast<QCheckBox *>(w)) continue;
        const bool ours = w->property(kMark).toBool();
        if (!ours && !w->styleSheet().isEmpty()) continue;
        w->setStyleSheet(own);
        w->setProperty(kMark, dark);
    }
}

bool Node2Window::eventFilter(QObject *obj, QEvent *ev)
{
    // A label / check box appearing later in this window (or in a dialog
    // opened from it, e.g. Compose) gets the Dark text colour like the rest.
    if (ev->type() == QEvent::Polish && m_dark && m_dark->isChecked()
        && (qobject_cast<QLabel *>(obj) || qobject_cast<QCheckBox *>(obj))) {
        QWidget *w = static_cast<QWidget *>(obj);
        bool mine = false;
        for (QObject *p = w->parent(); p && !mine; p = p->parent())
            mine = (p == this);
        if (mine && w->styleSheet().isEmpty() && !w->property("n2ThemeText").toBool()) {
            w->setProperty("n2ThemeText", true);
            w->setStyleSheet("color:#e0e0e0;");
        }
    }
    return QDialog::eventFilter(obj, ev);
}

QString Node2Window::n2Store(const QString &app) const
{
    return QString("Node2/%1/%2").arg(m_nodeCall.isEmpty() ? QStringLiteral("unknown") : m_nodeCall, app);
}

void Node2Window::setSigned(const QString &app, bool on)
{
    if (!m_apps.contains(app) || !m_apps[app].n2) return;
    AppTab &t = m_apps[app];
    t.n2->setStore(n2Store(app));
    if (on && !t.n2Signed && !m_nodeCall.isEmpty())
        QSettings(GetConfPath(), QSettings::IniFormat)
            .setValue(QString("Node2/%1/n2/%2").arg(m_nodeCall, app), true);
    t.n2Signed = on;
    t.rawBox->setVisible(on);
    t.n2->controls()->setVisible(on);           // its options, once it speaks Node 2.0
    t.stack->setCurrentWidget(on && !t.rawBox->isChecked() ? static_cast<QWidget *>(t.n2)
                                                          : static_cast<QWidget *>(t.view));
}

void Node2Window::loadRememberedApps()
{
    QSettings s(GetConfPath(), QSettings::IniFormat);
    const QString node = s.value("Node2/lastNode").toString();
    if (node.isEmpty()) {
        m_status->setText("Press Menu (?) at the node prompt to load the node's applications.");
        return;
    }
    m_nodeCall  = node;
    m_nodeAlias = s.value(QString("Node2/%1/alias").arg(node)).toString();
    m_nodeLabel->setText(QString("Node: %1 (%2)").arg(m_nodeCall, m_nodeAlias));
    setApps(s.value(QString("Node2/%1/apps").arg(node)).toStringList(), false);
}
