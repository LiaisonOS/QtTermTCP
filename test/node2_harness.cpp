#include <QApplication>
#include <QTabWidget>
#include <QPushButton>
#include <QLineEdit>
#include <QLabel>
#include <QComboBox>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <cstdio>
QStringList g_sent;
#include "Node2Window.h"
#include "N2Views.h"
#include <QStackedWidget>
#include <QTextBrowser>
#include "Bbs2Window.h"
#include "BBSCache.h"
#include <QFile>
QString g_activeNode;
QString liveActiveNode() { return g_activeNode; }
void liveSendBbsCommandQuiet(const QString &c) { g_sent << c; }
void liveRequestNodeHelp() {}
bool g_up = true;
QString GetConfPath() { return QStringLiteral("/tmp/n2test.ini"); }
void liveSendBbsCommand(const QString &c) { g_sent << c; }
void liveSendCommandNoEcho(const QString &c) { g_sent << c; }
#include "Bulletin.h"
bool liveBulletinSend(const Bulletin &) { return true; }
bool liveSessionIsTelnet() { return true; }
bool liveSessionConnected() { return g_up; }
Ui_ListenSession *liveActiveSession() { return reinterpret_cast<Ui_ListenSession*>(0x1234); }
static Ui_ListenSession *S = reinterpret_cast<Ui_ListenSession*>(0x1234);
static int fails = 0;
static void check(bool c, const char *w) { printf("  %s %s\n", c ? "OK  " : "FAIL", w); if (!c) ++fails; }
static void rx(Node2Window &w, const char *t) { QByteArray b(t); w.feed(S, b.constData(), b.size()); }
template<class T> T* find(QWidget *w, int tab) { auto *tw = w->findChild<QTabWidget*>(); return tw->widget(tab)->findChild<T*>(); }
template<> QPushButton* find<QPushButton>(QWidget *w, int tab) {      // the tab's Connect / Disconnect
  auto *tw = w->findChild<QTabWidget*>();
  for (auto *b : tw->widget(tab)->findChildren<QPushButton*>())
    if (QStringList{"Connect", "Connecting…", "Connected", "Disconnect"}.contains(b->text())) return b;
  return nullptr; }
int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QFile::remove("/tmp/n2test.ini");
  {
    BbsMessageParts m = parseBbsMessage(
        "\nFrom: VA2OPS\nTo: ALL@WW\nType/Status: B$\nDate/Time: 25-Nov 14:02Z\n"
        "Bid: 1234_VA2OPS\nTitle: Net tonight\n\nR:251125/1402Z 1234@VA2OPS.QC.CAN\n\nHello all\nNote: 20h\n\n\n");
    check(m.title == "Net tonight", "message: Title goes to the header");
    check(m.headers.size() == 5 && m.headers.first().first == "From" && m.headers.first().second == "VA2OPS",
          "message: From/To/Type/Date/Bid in the header");
    check(m.body.startsWith("R:251125") && m.body.endsWith("Note: 20h"), "message: body = the rest, trailing blanks trimmed");
    BbsMessageParts r = parseBbsMessage(
        "From: VA2OPS\nTo: WX\nType/Status: BN\nDate/Time: 25-Nov 20:02Z\nBid: 16920_VA2OPS\n"
        "Title: ON-SCON EN WX DIGEST\nTime: 2026-11-25 15:01 UTC\n===\n[1/1] SPECIAL WEATHER STATEMENT\n"
        " >> HAMILTON\nWhat: Northeast winds gusting up to 80 km/h. | When:\n===\n");
    check(r.title == "ON-SCON EN WX DIGEST" && r.headers.size() == 5
          && r.headers.last().first == "Bid", "real WX bulletin: header ends with Title");
    check(r.body.startsWith("Time: 2026-11-25 15:01 UTC\n===") && r.body.endsWith("===")
          && r.body.contains("What: Northeast"), "real WX bulletin: Time: and === stay in the body");
    BbsMessageParts p = parseBbsMessage("Just text\nNo header here");
    check(p.headers.isEmpty() && p.title.isEmpty() && p.body == "Just text\nNo header here", "no header: all body");
  }
  Node2Window w; auto *tabs = w.findChild<QTabWidget*>();
  rx(w, "MTLNDE:VA2OPS-7} BBS CHAT WX QRZ RMS CONNECT BYE INFO NODES PORTS ROUTES USERS MHEARD\r");
  check(tabs->count() == 6, "menu -> Node + 5 app tabs");
  {
    QCheckBox *nt = nullptr;
    for (auto *c : w.findChildren<QCheckBox*>()) if (c->parentWidget() == &w && c->text() == "No terminal") nt = c;
    check(nt && !nt->isHidden() && nt->isChecked(), "one global No terminal at the top, ON by default");
    check(w.hidesTerminal(S), "No terminal ON: the session's traffic stays out of the terminal");
    Bbs2Window *bv = tabs->widget(1)->findChild<Bbs2Window*>();
    QCheckBox *own = bv ? bv->findChild<QCheckBox*>() : nullptr;
    check(own && own->isHidden(), "BBS tab has no No terminal of its own");
    QPushButton *comp = nullptr, *rep = nullptr;
    for (auto *b : bv->findChildren<QPushButton*>()) {
        if (b->text().startsWith("Compose")) comp = b;
        if (b->text().startsWith("Reply")) rep = b;
    }
    check(comp && comp->isEnabled() && !comp->isHidden(), "BBS tab: Compose available");
    check(rep && !rep->isEnabled(), "BBS tab: Reply waits for a message on display");
    nt->setChecked(false);
    check(!w.hidesTerminal(S), "No terminal OFF: the terminal shows it again");
    nt->setChecked(true);
  }
  {
    QCheckBox *dk = nullptr;
    for (auto *c : w.findChildren<QCheckBox*>()) if (c->text() == "Dark") dk = c;
    check(dk && !dk->isChecked() && w.styleSheet().isEmpty(), "Dark: off by default (system colours)");
    dk->setChecked(true);
    check(w.styleSheet().contains("#1e1e1e"), "Dark on: dark style on the window");
    QLabel *prov = nullptr, *hdr = nullptr;
    for (auto *l : w.findChildren<QLabel*>()) {
        if (l->text() == "Prov") prov = l;
        if (l->textFormat() == Qt::RichText && !hdr) hdr = l;
    }
    check(prov && prov->styleSheet().contains("#e0e0e0"), "Dark: WX 'Prov' label carries the light colour itself");
    check(hdr && hdr->styleSheet().contains("#e0e0e0"), "Dark: BBS header values carry the light colour themselves");
    QLabel *later = new QLabel("added later", tabs->widget(1));
    later->ensurePolished();
    check(later->styleSheet().contains("#e0e0e0"), "Dark: a label created later gets it too");
    dk->setChecked(false);
    check(w.styleSheet().isEmpty(), "Dark off: back to system colours");
    check(prov->styleSheet().isEmpty() && hdr->styleSheet().isEmpty(), "Light: those label colours cleared again");
  }
  {
    QPlainTextEdit *wxv = find<QPlainTextEdit>(&w, 3);
    wxv->setPlainText("old WX text");
    QPushButton *clr = nullptr;
    for (auto *b : tabs->widget(3)->findChildren<QPushButton*>()) if (b->text() == "Clear") clr = b;
    const int before = g_sent.size();
    if (clr) clr->click();
    check(clr && wxv->toPlainText().isEmpty() && g_sent.size() == before, "app tab Clear empties its view, sends nothing");
    QPushButton *nclr = nullptr;
    for (auto *b : tabs->widget(0)->findChildren<QPushButton*>()) if (b->text() == "Clear") nclr = b;
    check(nclr != nullptr, "Node tab has Clear too");
  }
  // tab 1 = BBS, tab 3 = WX
  find<QPushButton>(&w, 1)->click();
  check(!g_sent.isEmpty() && g_sent.last() == "BBS S", "Connect sends \"BBS S\"");
  { const int before = g_sent.size(); find<QPushButton>(&w, 1)->click();
    check(g_sent.size() == before, "a click while Connecting… sends nothing");
    check(find<QPushButton>(&w, 1)->styleSheet().contains("#FFA500"), "Connecting… is orange"); }
  check(tabs->tabText(1).contains("BBS") && tabs->tabText(1).startsWith(QString::fromUtf8("●")), "BBS tab marked active");
  {
    Bbs2Window *bv = tabs->widget(1)->findChild<Bbs2Window*>();
    check(bv != nullptr, "BBS tab hosts the BBS 2.0 view");
    QComboBox *picker = bv->findChild<QComboBox*>();
    check(picker && picker->isHidden(), "no node picker in the BBS tab (this connection only)");
    QPushButton *load = nullptr;
    for (auto *b : bv->findChildren<QPushButton*>()) if (b->text().startsWith("Load")) load = b;
    { const int before = g_sent.size(); if (load) load->click();
      check(load && load->isEnabled() && g_sent.size() == before,
            "BBS 2.0 Load while connecting: shows the cache, sends nothing"); }
  }
  rx(w, "MTLNDE:VA2OPS-7} Connected to BBS\r");
  {
    Bbs2Window *bv = tabs->widget(1)->findChild<Bbs2Window*>();
    QPushButton *load = nullptr;
    for (auto *b : bv->findChildren<QPushButton*>()) if (b->text().startsWith("Load")) load = b;
    check(load && load->isEnabled(), "BBS 2.0 Load enabled once in the BBS");
  }
  rx(w, "Hello from the BBS\rde VA2OPS>");
  check(find<QPlainTextEdit>(&w, 1)->toPlainText().contains("Hello from the BBS"), "BBS text goes to the BBS tab");
  {
    g_activeNode = "VA2OPS";
    QLineEdit *in = find<QLineEdit>(&w, 1);
    check(in->styleSheet().contains("#ffffff"), "BBS command field is white");
    in->setText("R 16920");
    QMetaObject::invokeMethod(in, "returnPressed");
    QPlainTextEdit *readPane = nullptr;
    for (auto *e : tabs->widget(1)->findChild<Bbs2Window*>()->findChildren<QPlainTextEdit*>())
      if (e->toPlainText().contains("Reading message 16920")) readPane = e;
    check(g_sent.last() == "R 16920" && readPane, "typed R 16920 -> the reading pane follows it");
    g_activeNode.clear();
  }
  check(!find<QPlainTextEdit>(&w, 0)->toPlainText().contains("Hello from the BBS"), "...not to the Node tab");
  check(find<QLineEdit>(&w, 1)->isEnabled(), "BBS tab input enabled");
  check(!find<QPushButton>(&w, 3)->isEnabled(), "WX Connect disabled while in BBS");
  check(!find<QLineEdit>(&w, 3)->isEnabled(), "WX input disabled");
  printf("    banner: [%s] hidden=%d\n", qPrintable(find<QLabel>(&w, 3)->text()), find<QLabel>(&w, 3)->isHidden()); check(!find<QLabel>(&w, 3)->isHidden() && find<QLabel>(&w, 3)->text().contains("type B"), "WX shows quit-it-first (type B) banner");
  rx(w, "Returned to Node MTLNDE:VA2OPS-7\r");
  {
    Bbs2Window *bv = tabs->widget(1)->findChild<Bbs2Window*>();
    QPushButton *load = nullptr;
    for (auto *b : bv->findChildren<QPushButton*>()) if (b->text().startsWith("Load")) load = b;
    { const int before = g_sent.size(); if (load) load->click();
      check(load && load->isEnabled() && g_sent.size() == before,
            "BBS 2.0 Load after leaving the BBS: cache only, nothing sent"); }
  }
  check(find<QPushButton>(&w, 3)->isEnabled(), "after 'Returned to Node': WX Connect enabled again");
  check(!tabs->tabText(1).startsWith(QString::fromUtf8("●")), "BBS no longer marked active");
  find<QPushButton>(&w, 3)->click();
  rx(w, "MTLNDE:VA2OPS-7} Sorry, Application WX is not currently available\r");
  check(find<QPushButton>(&w, 1)->isEnabled(), "refused by the node -> back at node");
  find<QPushButton>(&w, 2)->click();          // CHAT
  rx(w, "MTLNDE:VA2OPS-7} Connected to CHAT\r");
  g_up = false; QMetaObject::invokeMethod(&w, "updateCommandState");
  check(!tabs->tabText(2).startsWith(QString::fromUtf8("●")), "link down -> CHAT ended");
  { Bbs2Window *bv = tabs->widget(1)->findChild<Bbs2Window*>();
    QComboBox *picker = bv ? bv->findChild<QComboBox*>() : nullptr;
    check(picker && !picker->isHidden(), "offline: the BBS tab shows the node picker (any cached node)");
    g_up = true; QMetaObject::invokeMethod(&w, "updateCommandState");
    check(picker && picker->isHidden(), "back online: picker hidden again (this connection only)");
    g_up = false; QMetaObject::invokeMethod(&w, "updateCommandState"); }
  // --- WX speaks Node 2.0 ---
  g_up = true; QMetaObject::invokeMethod(&w, "updateCommandState");
  {
    QStackedWidget *st = tabs->widget(3)->findChild<QStackedWidget*>();
    WxView *wx = tabs->widget(3)->findChild<WxView*>();
    check(st && wx && st->currentWidget() != wx, "WX tab: plain text until the app signs");
    find<QPushButton>(&w, 3)->click();
    rx(w, "WX Weather Service\r[LiaisonOS:WX-1.0:N2]\r");
    check(!g_sent.isEmpty() && g_sent.last() == "[LiaisonOS:QtTermTCP-2.5:N2]", "WX signed -> we answer with our signature");
    check(st->currentWidget() == wx, "WX tab switches to its view");
    rx(w, "Select language [E/F] (or L,M,region,city): @WX|HELLO|WX|1.0\r@WX|REGIONS|CANADA:QC,ON;USA:NY,PA\r");
    check(!g_sent.isEmpty() && g_sent.last() == "CITIES QC", "regions -> asks the cities of the default province");
    rx(w, "@WX|END\r@WX|CITIES|QC|Montreal;Quebec\r@WX|END\r");
    QComboBox *city = nullptr; QPushButton *get = nullptr;
    for (auto *c : tabs->widget(3)->findChildren<QComboBox*>()) if (c->count() == 2 && c->itemText(0) == "Montreal") city = c;
    for (auto *b : tabs->widget(3)->findChildren<QPushButton*>()) if (b->text() == "Get") get = b;
    check(city && get && get->isEnabled(), "cities filled, Get ready");
    city->setCurrentIndex(1);
    get->click();
    check(g_sent.last() == "GET E,N,QC,2", "Get sends one line: GET E,N,QC,2");
    rx(w, "@WX|BEGIN|F|Quebec|EC\r@WX|CUR|Light Snow|-3.1|NW 20 km/h|80%|101.2 kPa\r"
          "@WX|FC|THU|MAX 2 / MIN -5|40%||Cloudy.\r@WX|END\r");
    QTextBrowser *out = wx->findChild<QTextBrowser*>();
    check(out && out->toPlainText().contains("Light Snow") && out->toPlainText().contains("MAX 2 / MIN -5"),
          "forecast rendered in the view");
    QPlainTextEdit *raw = find<QPlainTextEdit>(&w, 3);
    check(raw && raw->toPlainText().contains("@WX|FC|THU"), "raw text keeps the exchange");
    QPushButton *cb = find<QPushButton>(&w, 3);
    check(cb->text() == "Disconnect" && cb->isEnabled(), "in WX: the Connect button reads Disconnect");
    check(cb->styleSheet().contains("#c62828"), "Disconnect is red");
    cb->click();
    check(g_sent.last() == "Q", "Disconnect sends WX's quit command (Q)");
    rx(w, "Returned to Node MTLNDE:VA2OPS-7\r");
    check(!get->isEnabled(), "left WX -> Get disabled");
    check(cb->text() == "Connect" && cb->isEnabled(), "back at the node -> Connect again");
    check(cb->styleSheet().contains("#2e7d32"), "Connect is green");
  }
  {
    Node2Window w2;                              // same node, later: view at once
    auto *t2 = w2.findChild<QTabWidget*>();
    WxView *wx2 = t2->widget(3)->findChild<WxView*>();
    QStackedWidget *st2 = t2->widget(3)->findChild<QStackedWidget*>();
    QComboBox *city2 = nullptr;
    for (auto *c : t2->widget(3)->findChildren<QComboBox*>()) if (c->findText("Quebec") >= 0) city2 = c;
    check(st2->currentWidget() == wx2 && city2 && city2->currentText() == "Quebec",
          "next visit: WX view and cached cities/selection without asking");
  }
  {   // quit commands of the node's apps
    Node2Window w3; auto *t3 = w3.findChild<QTabWidget*>();
    rx(w3, "MTLNDE:VA2OPS-7} BBS QRZ HAMQSL VOACAP FTPP ISDE CONNECT BYE INFO NODES PORTS ROUTES USERS MHEARD\r");
    struct { int tab; const char *app; const char *quit; } cases[] = {
        {2, "QRZ", "Q"}, {4, "VOACAP", "quit"}, {5, "FTPP", "QUIT"}, {6, "ISDE", "Q"} };
    for (auto &c : cases) {
        find<QPushButton>(&w3, c.tab)->click();
        rx(w3, (QString("MTLNDE:VA2OPS-7} Connected to ") + c.app + "\r").toUtf8().constData());
        QPushButton *b = find<QPushButton>(&w3, c.tab);
        const bool shows = b->text() == "Disconnect";
        b->click();
        check(shows && g_sent.last() == c.quit, qPrintable(QString("%1: Disconnect sends \"%2\"").arg(c.app, c.quit)));
        rx(w3, "Returned to Node MTLNDE:VA2OPS-7\r");
    }
    find<QPushButton>(&w3, 3)->click();      // HAMQSL: returns by itself
    rx(w3, "MTLNDE:VA2OPS-7} Connected to HAMQSL\r");
    check(find<QPushButton>(&w3, 3)->text() == "Connected" && !find<QPushButton>(&w3, 3)->isEnabled(),
          "HAMQSL: no Disconnect (it returns by itself)");
    rx(w3, "Returned to Node MTLNDE:VA2OPS-7\r");
    check(find<QPushButton>(&w3, 3)->text() == "Connect", "HAMQSL back at the node by itself");
  }
  printf(fails ? "FAILED %d\n" : "ALL OK\n", fails); return fails ? 1 : 0;
}
