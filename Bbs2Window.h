/*
 * Bbs2Window.h
 *
 * BBS 2.0 — a GUI front-end to the BBS, hosted as a window inside QtTermTCP
 * (so it only works on a build that supports it). The terminal stays a
 * terminal; this renders BBS data natively: the bulletin/message list is a
 * real table and a message opens in a reading pane — never the raw LL/R dump.
 *
 * Menus drive it (there is no command line): Load latest (LL N), My mail (LM),
 * and a message-number Range (L a-b); a row opens its body (R n).
 *
 * Slice 1 (this file): the window + list + read pane, populated from the local
 * BBS cache (offline, instant). Slice 2 wires a node-side Python relay so the
 * menu actions fetch live and personal mail / uncached reads work.
 *
 * Author : Sylvain Deguire (VA2OPS)
 */

#ifndef BBS2WINDOW_H
#define BBS2WINDOW_H

#include <QDialog>
#include <QList>
#include <QVariantMap>
#include <QPair>
#include <QStringList>

class QComboBox;
class QSpinBox;
class QPushButton;
class QTableWidget;
class QPlainTextEdit;
class QLabel;
class QCheckBox;
class QFrame;
class QHBoxLayout;
class QSplitter;

// A message as the BBS's "R n" sends it: header lines (From:, To:,
// Type/Status:, Date/Time:, Bid:, Title:), a blank line, then the body.
struct BbsMessageParts {
    QList<QPair<QString, QString>> headers;   // in order, Title excluded
    QString title;
    QString body;
};
BbsMessageParts parseBbsMessage(const QString &raw);

class Bbs2Window : public QDialog
{
    Q_OBJECT

public:
    explicit Bbs2Window(QWidget *parent = nullptr);

    // Embedded in Node 2.0's BBS tab: BBS commands are only allowed while the
    // BBS is the active application there. Locked = cache browsing only.
    void setEmbeddedLock(bool locked, const QString &why);
    // Embedded: always the node of the live connection — no node picker.
    void setEmbedded(bool on);
    // Embedded, not in the BBS: whose cache to show (the name the cache gave
    // this node's BBS on the last visit), so it can be read offline.
    void setOfflineNode(const QString &cacheNode);
    QString liveCacheNode() const;        // the live BBS's cache name, if in it
    // Its top bar - Node 2.0 puts Connect / Clear on it (one row).
    QHBoxLayout *toolbar() const { return m_bar; }
    // A command typed in Node 2.0's BBS tab: "R n" opens message n in the
    // reading pane, a list command (LL, LM, L a-b, L> call, ...) shows that
    // reply in the list - as if the matching button or row had been used.
    void followTypedCommand(const QString &cmd);

private slots:
    void reloadNodes();
    void loadLatest();
    void loadMine();
    void loadRange();
    void loadFiltered(char kind);      // L> to / L< from / L@ at a callsign
    void showFiles(bool ask = true);   // the BBS's files: FILES, then READ <name>
    void onRowClicked();
    void onRowActivated();
    void onMessageStored(const QString &node, int msgId);
    void onBulletinsUpdated(const QString &node);
    void onDisconnected(const QString &node);
    void compose();            // new bulletin / message
    void reply();              // reply to the message on display
    void updateCommandState(); // enable/disable fetch controls by connection

private:
    enum View { ViewLatest, ViewRange, ViewFilter, ViewLastList };

    QString currentNode() const;
    void populate(const QList<QVariantMap> &rows);
    void refreshCurrent();     // re-show the current view (Latest/Range) from cache
    void displayRow(int row, bool fetchIfMissing);
    void markRowCached(int msgId);
    void showMessage(int row, const QString &raw);   // header stays, body scrolls
    void showNotice(const QString &text);            // no message: plain text, no header
    void sendBbs(const QString &cmd);  // over the live session, quiet if "No terminal"
    bool canSend() const;              // link up, and not locked by Node 2.0
    void applyLayout(bool vertical);   // list beside the message (mail-client view)

    View m_view = ViewLatest;
    int  m_rangeLo = 0;
    int  m_rangeHi = 0;
    char    m_filterKind = '>';       // '>' to, '<' from, '@' at
    QString m_lastListCmd = "LM";     // what the ViewLastList list came from
    QString m_filterCall;

    QString m_pendingNode;        // a double-clicked read awaiting the BBS reply
    int     m_pendingMsgId = -1;

    QComboBox      *m_nodeCombo;
    QComboBox      *m_layout = nullptr;   // Horizontal (list above) / Vertical (list left)
    QSplitter      *m_split = nullptr;
    QSpinBox       *m_latestSpin;
    QPushButton    *m_latestBtn;
    QPushButton    *m_mineBtn;
    QPushButton    *m_rangeBtn;
    QPushButton    *m_listBtn = nullptr;   // List… To (L>) / From (L<) / At (L@)
    QPushButton    *m_filesBtn = nullptr;  // Files… (FILES / READ <name>)
    // Files window
    QDialog        *m_filesDlg = nullptr;
    QTableWidget   *m_filesTable = nullptr;
    QPlainTextEdit *m_fileView = nullptr;
    QLabel         *m_filesStatus = nullptr;
    QPushButton    *m_filesRefresh = nullptr;
    QString         m_pendingFile;          // READ <name> awaiting the reply
    void fillFiles();
    void openFile(const QString &name, bool forceRead);
    QPushButton    *m_composeBtn = nullptr;
    QPushButton    *m_replyBtn = nullptr;
    QPushButton    *m_clearOldBtn = nullptr;   // remove cached bulletins older than the selected one
    void clearOlder();
    QPushButton    *m_outboxBtn = nullptr;   // Bulletins… (Pending / Sent / Failed)
    QDialog        *m_outboxDlg = nullptr;
    // The message on display (for Reply)
    QString         m_curFrom, m_curTo, m_curType, m_curTitle;
    QTableWidget   *m_table;
    QPlainTextEdit *m_read;        // the body (scrolls)
    QFrame         *m_hdr = nullptr;       // fixed header above the body
    QLabel         *m_hdrTitle = nullptr;
    QLabel         *m_hdrFields = nullptr;     // left: From / To / Type
    QLabel         *m_hdrRight = nullptr;      // right: Date/Time, Bid under it
    QLabel         *m_status;
    QCheckBox      *m_noTerm;      // "No terminal" - keep the exchange out of the terminal
    bool            m_locked = false;
    bool            m_embedded = false;
    QString         m_offlineNode;
    bool            m_pickShown = false;  // embedded: node picker shown (offline only)
    QHBoxLayout    *m_bar = nullptr;
    QLabel         *m_nodeTitle = nullptr;
    QString         m_lockWhy;
};

// Implemented in QtTermTCP.cpp: send a command over the active session (like
// typing it) so the BBS2 window can issue R/LL/... on RF or Telnet.
void liveSendBbsCommand(const QString &cmd);
void liveSendBbsCommandQuiet(const QString &cmd);
// True if the active session has a live link (any transport) to send over.
bool liveSessionConnected();

#endif // BBS2WINDOW_H
