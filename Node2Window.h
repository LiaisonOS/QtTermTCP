/*
 * Node 2.0 — the node's menu as tabs, hosted as a window inside QtTermTCP.
 *
 * Author : Sylvain Deguire (VA2OPS)
 *
 * The node's "?" reply lists its applications (BBS, CHAT, RMS, WX, ...) ahead
 * of the built-in commands (CONNECT BYE INFO NODES PORTS ROUTES USERS MHEARD).
 * Each application becomes a tab next to the "Node" tab. The window follows
 * one session (the active one when it was opened).
 *
 * One application at a time (that is how LinBPQ works): a tab's Connect sends
 * "<APP> S" (S = return to the node when the app ends); while an app is active
 * only its tab takes input, the others show a "quit it first" banner. The
 * user quits the app by hand; "Returned to Node" or a link drop unlocks.
 */
#pragma once

#include <QDialog>
#include <QMap>
#include <QStringList>

class QTabWidget;
class QPlainTextEdit;
class QLineEdit;
class QPushButton;
class QLabel;
class QCheckBox;
class Ui_ListenSession;
class Bbs2Window;
class N2AppView;
class QStackedWidget;

class Node2Window : public QDialog
{
    Q_OBJECT

public:
    explicit Node2Window(QWidget *parent = nullptr);
    ~Node2Window() override;

    // Everything the bound session receives (from ProcessReceivedData).
    // quiet = a BBS 2.0 "No terminal" reply: parsed, not shown in the tab text.
    void feed(Ui_ListenSession *sess, const char *data, int len, bool quiet = false);

    // "No terminal" (top right, default ON): everything this window sends, and
    // everything its session receives while it is open, stays out of the
    // terminal - it shows in the tabs only.
    bool noTerminal() const;
    bool hidesTerminal(Ui_ListenSession *sess) const;

protected:
    // Dark: colours labels / check boxes created later (Compose, new tabs).
    bool eventFilter(QObject *obj, QEvent *ev) override;

private slots:
    void requestMenu();          // send "?" at the node
    void sendFromNodeTab();
    void updateCommandState();
    void connectApp(const QString &app);
    void sendFromAppTab(const QString &app);

private:
    struct AppTab {
        QWidget        *page = nullptr;
        QPlainTextEdit *view = nullptr;
        QLabel         *banner = nullptr;   // "quit the active app first"
        QPushButton    *connectBtn = nullptr;
        QLineEdit      *input = nullptr;
        Bbs2Window     *bbsView = nullptr;  // BBS tab: the BBS 2.0 list + reading pane
        N2AppView      *n2 = nullptr;       // app with a Node 2.0 view (e.g. WX)
        QStackedWidget *stack = nullptr;    // n2 view / raw text
        QCheckBox      *rawBox = nullptr;   // show the raw text instead of the view
        bool            n2Signed = false;   // the app signed its banner (now or before)
    };

    QPlainTextEdit *makeView();
    void appendTo(QPlainTextEdit *view, const QString &text);
    void handleLine(const QString &line);
    void setApps(const QStringList &apps, bool remember);
    void loadRememberedApps();
    QPlainTextEdit *activeView() const;      // where received text goes now
    void enterApp(const QString &app);       // the app is (being) entered
    void backToNode(const QString &why);     // the app ended
    QString exitHint(const QString &app) const;
    QString exitCommand(const QString &app) const;   // "" = not known
    void quitApp(const QString &app);
    void send(const QString &cmd);           // over the session, no echo if "No terminal"
    void setSigned(const QString &app, bool on);   // switch the tab to its N2 view
    QString n2Store(const QString &app) const;
    void applyTheme(bool dark);

    Ui_ListenSession *m_sess = nullptr;     // the session this window follows
    QString           m_nodeCall;           // e.g. VA2OPS-7 (from "ALIAS:CALL}")
    QString           m_nodeAlias;          // e.g. MTLNDE
    QByteArray        m_lineBuf;            // raw bytes until a line ends

    QTabWidget       *m_tabs = nullptr;
    QPlainTextEdit   *m_nodeView = nullptr;
    QLineEdit        *m_nodeInput = nullptr;
    QPushButton      *m_menuBtn = nullptr;
    QCheckBox        *m_noTerm = nullptr;
    QCheckBox        *m_dark = nullptr;      // dark / light theme for this window
    QLabel           *m_nodeLabel = nullptr;
    QLabel           *m_status = nullptr;
    QLabel           *m_nodeBanner = nullptr;
    QString           m_activeApp;          // empty = at the node
    bool              m_connectPending = false;  // sent "<APP> S", no answer yet
    QMap<QString, AppTab> m_apps;           // app name -> its tab
    QStringList       m_appOrder;
};

extern Node2Window *g_node2;

// Bridges into QtTermTCP.cpp (same as BBS 2.0 uses)
void liveSendBbsCommand(const QString &cmd);
void liveSendCommandNoEcho(const QString &cmd);
bool liveSessionConnected();
Ui_ListenSession *liveActiveSession();
